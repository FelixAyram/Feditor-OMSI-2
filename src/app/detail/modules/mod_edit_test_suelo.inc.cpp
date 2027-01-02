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
        float speed = 0.f, home_x = 0.f, home_y = 0.f, far_x = 0.f, far_y = 0.f;
        int home_gone = 0;
        int tab_wait = 0;
        double water_at = 0.0;
        std::string slowest_what;
        double slowest = 0.0, asked = 0.0;
        Act act;
        std::vector<Act> list;
        std::vector<Print> trail; // the map after each step
        Print before, after, files0, files1;
        std::mt19937 rnd;
        // things changed while their tile is out of memory
        struct Spot {
            std::int32_t gx, gy;
            float x, y;
            std::size_t posts; // what stands along the street
        };
        using Spots = std::map<std::string, std::vector<Spot>>;
        Spots all0;
        std::map<std::string, std::pair<float, float>> moved;
        std::set<std::string> gone;
        std::map<std::string, TileAt> into; // (the tile it has to be written in)
        std::set<std::int32_t> posts;       // put along streets for the test
        int round = 0;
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
                const auto n = omsi::path_utf8(tpl->texture_path.filename());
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
            const auto n = omsi::path_utf8(map.filename());
            f[n] = etg_file(map, false);
            f[n + ".terrain"] = etg_file(std::filesystem::path(map).concat(".terrain"), false);
            if (const auto h = etg_file(std::filesystem::path(map).concat(".water"), false)) f[n + ".water"] = h;
            for (int l = 1; l <= etg_layers(); ++l)
                if (const auto h = etg_file(editor::ground_layer_mask_path(map, l), true)) f[n + "." + std::to_string(l) + ".dds"] = h;
        }
        return f;
    };
    // where every street and object is, in the files of the whole map
    const auto etg_all = [&]() {
        EditTestGround::Spots f;
        for (const auto& g : cfg.global.tiles) {
            auto t = map::load_map_tile(etg_map(g.grid_x, g.grid_y), cfg.omsi_root);
            if (!t) continue;
            t->path = g.tile_path;
            t->grid_x = g.grid_x;
            t->grid_y = g.grid_y;
            map::fit_tile_to_grid(*t, cfg.global);
            const auto [rx, ry] = tile_rel(g.grid_x, g.grid_y);
            std::map<std::int32_t, std::size_t> posts;
            for (const auto& a : t->spline_attachments) ++posts[a.spline_index];
            for (std::size_t i = 0; i < t->splines.size(); ++i) {
                const auto& s = t->splines[i];
                f["spline " + std::to_string(s.id)].push_back({g.grid_x, g.grid_y, s.position.x + rx, s.position.y + ry, posts[static_cast<std::int32_t>(i)]});
            }
            for (const auto& o : t->objects) f["object " + std::to_string(o.id)].push_back({g.grid_x, g.grid_y, o.position.x + rx, o.position.y + ry, 0});
        }
        return f;
    };
    // the files against what they were, with the changes made or undone
    const auto etg_say_all = [&](const std::string& what, bool changed) {
        const auto now = etg_all();
        std::string why;
        int n = 0;
        const auto bad = [&](const std::string& k, const std::string& w) {
            if (++n <= 6) why += (why.empty() ? "" : "; ") + k + " " + w;
        };
        for (const auto& [k, was] : etg.all0) {
            const auto it = now.find(k);
            const std::size_t c = it == now.end() ? 0 : it->second.size();
            if (changed && etg.gone.count(k)) {
                if (c) bad(k, "deleted, still in " + std::to_string(c));
                continue;
            }
            const auto m = etg.moved.find(k);
            const std::size_t want = changed && m != etg.moved.end() ? 1 : was.size();
            if (c != want) {
                bad(k, "in " + std::to_string(c) + " tiles, not " + std::to_string(want));
                continue;
            }
            for (std::size_t i = 0; i < c; ++i) {
                const auto &a = was[i], &b = it->second[i];
                const bool mine = changed && m != etg.moved.end();
                const float x = mine ? m->second.first : a.x, y = mine ? m->second.second : a.y;
                if (std::hypot(b.x - x, b.y - y) > 0.02f) bad(k, "is " + std::to_string(std::hypot(b.x - x, b.y - y)) + " m off");
                else if (!mine && (a.gx != b.gx || a.gy != b.gy)) bad(k, "went to another tile");
                else if (const auto in = etg.into.find(k); mine && in != etg.into.end() && in->second != TileAt{b.gx, b.gy}) bad(k, "is not in the tile it was moved to");
                else if (a.posts != b.posts) bad(k, "has " + std::to_string(b.posts) + " things along it, not " + std::to_string(a.posts));
            }
        }
        for (const auto& [k, v] : now)
            if (!etg.all0.count(k)) bad(k, "is new");
        etg_say(what, n == 0, std::to_string(n) + ": " + why);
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
            for (int k = 0; k < 3 && std::isfinite(on_path.x); ++k) {
                auto& q = add(k == 2 ? "traffic_brush_same" : k ? "traffic_brush_again" : "traffic_brush");
                q.nothing = k == 2; // (what it has already: no step)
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
            while (a.rule && a.nothing) a = T.list[T.rnd() % T.list.size()]; // (what the path has by then is not known)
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
            if (!omsi::path_utf8(cfg.global.root).empty() && omsi::path_utf8(cfg.global.root).find("zz137_") == std::string::npos) {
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
            // -- a map that is not in memory whole: far away and back, saved again ------------------------------------------
            if (cfg.global.tiles.size() <= world.tiles().size()) {
                T.wait = 0;
                T.phase = 63;
                return;
            }
            T.before = etg_print();
            T.files1 = etg_files();
            float farthest = 0.f;
            for (const auto& g : cfg.global.tiles) {
                const auto [x, y] = tile_rel(g.grid_x, g.grid_y);
                const float half = tile_size_at(g.grid_x, g.grid_y) * 0.5f, d = std::hypot(x + half - T.home_x, y + half - T.home_y);
                if (d > farthest) farthest = d, T.far_x = x + half, T.far_y = y + half;
            }
            T.home_gone = 0;
            T.held = 0;
            T.phase = 50;
            return;
        }
        case 50: // (there: until the tiles of the start are gone, or half a minute)
        case 51: {
            const bool out = T.phase == 50;
            camera.target_x = out ? T.far_x : T.home_x;
            camera.target_y = out ? T.far_y : T.home_y;
            camera.target_z = sample_terrain_editor_xy(camera.target_x, camera.target_y);
            ++T.held;
            if (!settled() || T.held < 240) return;
            std::size_t here = 0;
            for (const auto& t : world.tiles()) here += T.before.count("height " + std::to_string(t.grid_x) + "," + std::to_string(t.grid_y));
            std::size_t all = 0;
            for (const auto& [k, v] : T.before) all += k.rfind("height ", 0) == 0;
            if (out) {
                if (here == all && T.held < 1800) return;
                T.home_gone = static_cast<int>(all - here);
                log::info("edit_test suelo trip " + std::to_string(T.home_gone) + " of " + std::to_string(all) + " tiles left memory");
                T.held = T.wait = 0;
                T.phase = 51;
                return;
            }
            if (here < all && T.held < 1800) return;
            etg_say("trip leaves tiles", T.home_gone > 0, "none left memory");
            auto now = etg_print();
            for (auto it = now.begin(); it != now.end();) it = T.before.count(it->first) ? std::next(it) : now.erase(it); // (more tiles may be here now)
            for (auto& [k, v] : now) // (read again from the text of the file)
                if (k.rfind("spline ", 0) == 0 && std::fabs(etg_float(v) - etg_float(T.before[k])) <= (std::max)(0.002f, std::fabs(etg_float(v)) * 1e-5f)) v = T.before[k];
            const auto d = etg_diff(T.before, now, {"objects", "water drawn", "drawn ", "texture "});
            etg_say("trip and back", d.empty(), d);
            for (auto& t : world.tiles_mut()) mark_tile_dirty(t.grid_x, t.grid_y); // (all written: the script looks for what is missing)
            begin_save_job();
            T.wait = 0;
            T.phase = 52;
            return;
        }
        case 52: {
            if (!settled()) return;
            auto now = etg_files();
            for (auto it = now.begin(); it != now.end();) it = T.files1.count(it->first) ? std::next(it) : now.erase(it);
            const auto d = etg_diff(T.files1, now);
            etg_say("save after the trip", d.empty(), d);
            T.phase = 63;
            return;
        }
        // -- things along a street: it goes to the tile beside with them ----------------------------------------------------
        case 63: { // (two on the one to move, one on every street that ends over another tile than its own)
            const map::MapObjectInst* like = nullptr;
            for (const auto& o : edit_objects)
                if (!spline_attach_spawn_ids.count(o.id) && o.obj_type != 4 && !like) like = &o;
            if (!like && !edit_objects.empty()) like = &edit_objects.front();
            const auto sco = like ? like->sco_path : std::filesystem::path{};
            std::unordered_map<std::int32_t, const map::SplineInst*> now;
            for (const auto& s : edit_splines) now.emplace(s.id, &s);
            T.moved.clear();
            T.gone.clear();
            T.into.clear();
            T.extra = 0;
            const auto put = [&](const map::MapTileData& t, std::int32_t id, float along) {
                EditSplineAttachmentEntry e{};
                e.att.sco_path = sco;
                e.att.instance_id = next_object_id();
                e.att.offset_x = 4.f;
                e.att.offset_along = along;
                e.tile_gx = t.grid_x;
                e.tile_gy = t.grid_y;
                e.tile_spline_count = static_cast<std::int32_t>(t.splines.size());
                e.parent_spline_id = id;
                T.posts.insert(e.att.instance_id);
                edit_spline_attachments.push_back(std::move(e));
            };
            for (const auto& t : world.tiles()) {
                if (!like) break;
                const auto [rx, ry] = tile_rel(t.grid_x, t.grid_y);
                const float m = tile_size_at(t.grid_x, t.grid_y);
                const map::MapTileData* beside = nullptr;
                for (const auto& b : world.tiles())
                    if (b.grid_y == t.grid_y && std::abs(b.grid_x - t.grid_x) == 1) beside = &b;
                for (const auto& s0 : t.splines) {
                    const auto it = now.find(s0.id);
                    if (it == now.end() || it->second->set_id != 0 || it->second->length < 6.f) continue;
                    const auto& s = *it->second;
                    const float lx = s.position.x - rx, ly = s.position.y - ry;
                    const auto end = spline::evaluate_spline(s, s.length);
                    const bool crosses = end.x < rx || end.y < ry || end.x > rx + m || end.y > ry + m;
                    if (crosses) put(t, s.id, 2.f);
                    else if (!T.extra && beside && lx > 2.f && ly > 2.f && lx < m - 2.f && ly < m - 2.f) {
                        put(t, s.id, 1.f);
                        put(t, s.id, 4.f);
                        T.extra = s.id;
                        const std::string k = "spline " + std::to_string(s.id);
                        const auto [bx, by] = tile_rel(beside->grid_x, beside->grid_y);
                        T.moved[k] = {s.position.x + bx - rx, s.position.y + by - ry};
                        T.into[k] = {beside->grid_x, beside->grid_y};
                    }
                }
            }
            etg_say("along finds a street", T.extra != 0, "none with a tile beside it");
            for (auto& t : world.tiles_mut()) mark_tile_dirty(t.grid_x, t.grid_y);
            begin_save_job();
            T.wait = 0;
            T.phase = 64;
            return;
        }
        case 64: {
            if (!settled()) return;
            T.all0 = etg_all();
            std::size_t n = 0;
            for (const auto& [k, v] : T.all0)
                for (const auto& s : v) n += s.posts;
            etg_say("along saved", n >= T.posts.size(), std::to_string(n) + " of " + std::to_string(T.posts.size()) + " in the files");
            log::info("edit_test suelo along " + std::to_string(T.posts.size()) + " things put, spline " + std::to_string(T.extra) + " to move");
            T.steps0 = undo_stack.size();
            push_undo("edit_test_along");
            for (auto& s : edit_splines) {
                if (s.id != T.extra) continue;
                const auto to = T.moved["spline " + std::to_string(s.id)];
                persist_editor_xy(s.position.x, s.position.y);
                s.position.x = to.first, s.position.y = to.second;
                touch_edited_spline(s);
                remesh_spline_one(s, false, false);
            }
            begin_save_job();
            T.wait = 0;
            T.phase = 65;
            return;
        }
        case 65: // saved, undone, saved, redone, saved, undone, saved
        case 67:
        case 69:
            if (!settled()) return;
            etg_say_all(T.phase == 65 ? "along moved and saved" : T.phase == 67 ? "along undone and saved" : "along redone and saved", T.phase != 67);
            ++T.phase;
            return step(T.phase == 68 ? 1 : -1);
        case 66:
        case 68:
        case 70:
            if (!settled()) return;
            if (T.phase == 68 ? !redo_stack.empty() : undo_stack.size() > T.steps0) return step(T.phase == 68 ? 1 : -1);
            begin_save_job();
            T.wait = 0;
            ++T.phase;
            return;
        case 71: {
            if (!settled()) return;
            etg_say_all("along undone again and saved", false);
            T.moved.clear();
            T.into.clear();
            if (cfg.global.tiles.size() <= world.tiles().size()) {
                T.phase = 72;
                return;
            }
            // -- moved and deleted while their tile is out of memory: a street of it that is still seen, and what stands less
            //    than 1 m inside the edge of the tile beside it --------------------------------------------------------------
            T.round = 0;
            T.held = 0;
            T.phase = 53;
            return;
        }
        case 53: {
            camera.target_x = T.far_x;
            camera.target_y = T.far_y;
            camera.target_z = sample_terrain_editor_xy(camera.target_x, camera.target_y);
            ++T.held;
            if (!settled() || T.held < 240) return;
            std::set<TileAt> here;
            for (const auto& t : world.tiles()) here.insert({t.grid_x, t.grid_y});
            const auto out = [&](std::int32_t id) {
                const auto it = away_home_spl.find(id);
                return it != away_home_spl.end() && !here.count(it->second);
            };
            std::vector<std::int32_t> spl, obj;
            for (const auto& s : edit_splines)
                if (out(s.id) && s.set_id == 0) spl.push_back(s.id);
            if (spl.size() < 2 && T.held < 1800) return;
            if (T.round == 1) { // (the same again by redo, and home with it not saved)
                if (!redo_stack.empty()) return step(1);
                T.held = T.wait = 0;
                T.phase = 59;
                return;
            }
            std::unordered_set<std::int32_t> child;
            for (const auto& a : edit_attachments) child.insert(a.child_id);
            for (const auto& o : edit_objects) {
                if (spline_attach_spawn_ids.count(o.id) || child.count(o.id)) continue;
                for (const auto& t : world.tiles()) {
                    const auto [rx, ry] = tile_rel(t.grid_x, t.grid_y);
                    const float m = tile_size_at(t.grid_x, t.grid_y), lx = o.position.x - rx, ly = o.position.y - ry;
                    if (lx < 0.f || ly < 0.f || lx >= m || ly >= m) continue;
                    const bool edge = (lx < 1.f && !here.count({t.grid_x - 1, t.grid_y})) || (ly < 1.f && !here.count({t.grid_x, t.grid_y - 1})) ||
                                      (lx > m - 1.f && !here.count({t.grid_x + 1, t.grid_y})) || (ly > m - 1.f && !here.count({t.grid_x, t.grid_y + 1}));
                    if (edge) obj.push_back(o.id);
                }
            }
            std::sort(spl.begin(), spl.end());
            std::sort(obj.begin(), obj.end());
            etg_say("trip edit finds what to change", spl.size() >= 2 && obj.size() >= 2, std::to_string(spl.size()) + " streets, " + std::to_string(obj.size()) + " objects");
            if (spl.size() < 2) {
                T.phase = 72;
                return;
            }
            T.all0 = etg_all();
            const auto along = [&](std::int32_t id) { // (one with things along it is the better one to delete)
                const auto it = T.all0.find("spline " + std::to_string(id));
                return it == T.all0.end() || it->second.empty() ? std::size_t{0} : it->second.front().posts;
            };
            std::stable_sort(spl.begin(), spl.end(), [&](auto a, auto b) { return along(a) > along(b); });
            T.steps0 = undo_stack.size();
            push_undo("edit_test_move");
            for (auto& s : edit_splines) {
                if (s.id != spl[1]) continue;
                persist_editor_xy(s.position.x, s.position.y);
                s.position.x += 3.f, s.position.y += 2.f;
                touch_edited_spline(s);
                remesh_spline_one(s, false, false);
                T.moved["spline " + std::to_string(s.id)] = {s.position.x, s.position.y};
            }
            for (auto& o : edit_objects) {
                if (obj.size() < 2 || o.id != obj[0]) continue;
                persist_editor_xy(o.position.x, o.position.y);
                o.position.x += 3.f, o.position.y += 2.f;
                touch_edited_object(o);
                sync_object_gpu(o);
                T.moved["object " + std::to_string(o.id)] = {o.position.x, o.position.y};
            }
            push_undo("edit_test_delete");
            {
                const auto id = spl[0];
                T.gone.insert("spline " + std::to_string(id));
                for (const auto& s : edit_splines)
                    if (s.id == id) persist_editor_xy(s.position.x, s.position.y);
                mark_editor_spline_deleted(id);
                purge_path_rails_for_owner(id, false);
                if (auto* g = find_spline_gpu(id)) {
                    g->alive = false;
                    for (const auto c : g->chunks) renderer.set_chunk_visible(c, false);
                }
                std::erase_if(edit_splines, [&](const auto& s) { return s.id == id; });
                std::erase_if(transient_splines, [&](const auto& s) { return s.id == id; });
            }
            if (obj.size() >= 2) {
                const auto id = obj[1];
                T.gone.insert("object " + std::to_string(id));
                for (const auto& o : edit_objects)
                    if (o.id == id) persist_editor_xy(o.position.x, o.position.y);
                mark_editor_object_deleted(id);
                purge_path_rails_for_owner(id, true);
                for (auto& sp : scene_places) {
                    if (sp.object_id != id) continue;
                    sp.alive = false;
                    if (!sp.is_tree) renderer.set_chunk_visible(sp.chunk, false);
                }
                std::erase_if(edit_objects, [&](const auto& o) { return o.id == id; });
                std::erase_if(transient_objects, [&](const auto& o) { return o.id == id; });
            }
            selected_object = selected_spline = -1;
            group_sel_obj.clear();
            group_sel_spl.clear();
            {
                std::string s;
                for (const auto& [k, p] : T.moved) s += " " + k + " moved";
                for (const auto& k : T.gone) s += " " + k + " deleted (" + std::to_string(T.all0[k].empty() ? 0 : T.all0[k].front().posts) + " along it)";
                log::info("edit_test suelo trip edit" + s);
            }
            begin_save_job();
            T.wait = 0;
            T.phase = 54;
            return;
        }
        case 54:
        case 55:
        case 56:
        case 57:
        case 58: // (still there: saved, undone, saved, redone, saved)
            camera.target_x = T.far_x;
            camera.target_y = T.far_y;
            if (!settled()) return;
            if (T.phase == 54) etg_say_all("trip edit saved", true);
            if (T.phase == 56) etg_say_all("trip edit undone and saved", false);
            if (T.phase == 58) {
                etg_say_all("trip edit redone and saved", true);
                T.held = T.wait = 0;
                T.phase = 59;
                return;
            }
            if (T.phase == 54 || T.phase == 56) {
                ++T.phase;
                return step(T.phase == 55 ? -1 : 1);
            }
            if (T.phase == 55 ? undo_stack.size() > T.steps0 : !redo_stack.empty()) return step(T.phase == 55 ? -1 : 1);
            begin_save_job();
            T.wait = 0;
            ++T.phase;
            return;
        case 59: { // home again
            camera.target_x = T.home_x;
            camera.target_y = T.home_y;
            camera.target_z = sample_terrain_editor_xy(camera.target_x, camera.target_y);
            ++T.held;
            if (!settled() || T.held < 240) return;
            std::size_t back = 0, all = 0;
            for (const auto& t : world.tiles()) back += T.before.count("height " + std::to_string(t.grid_x) + "," + std::to_string(t.grid_y));
            for (const auto& [k, v] : T.before) all += k.rfind("height ", 0) == 0;
            if (back < all && T.held < 1800) return;
            std::map<std::string, std::vector<std::pair<float, float>>> seen;
            for (const auto& s : edit_splines) seen["spline " + std::to_string(s.id)].push_back({s.position.x, s.position.y});
            for (const auto& o : edit_objects) seen["object " + std::to_string(o.id)].push_back({o.position.x, o.position.y});
            std::string why;
            for (const auto& [k, p] : T.moved)
                if (const auto& v = seen[k]; v.size() != 1 || std::hypot(v[0].first - p.first, v[0].second - p.second) > 0.02f) why += " " + k + " x" + std::to_string(v.size());
            for (const auto& k : T.gone)
                if (!seen[k].empty()) why += " " + k + " is back";
            const std::string name = T.round ? "trip edit not saved, " : "trip edit ";
            etg_say(name + "on the screen at home", why.empty(), why);
            if (T.round == 0) // (all written, to see that none is written twice)
                for (auto& t : world.tiles_mut()) mark_tile_dirty(t.grid_x, t.grid_y);
            begin_save_job();
            T.wait = 0;
            T.phase = 60;
            return;
        }
        case 60:
            if (!settled()) return;
            etg_say_all(T.round ? "trip edit not saved, saved at home" : "trip edit saved at home", true);
            T.phase = 61;
            return step(-1);
        case 61:
            if (!settled()) return;
            if (undo_stack.size() > T.steps0) return step(-1);
            begin_save_job();
            T.wait = 0;
            T.phase = 62;
            return;
        case 62:
            if (!settled()) return;
            etg_say_all(T.round ? "trip edit not saved, undone at home" : "trip edit undone at home", false);
            if (++T.round > 1) {
                T.phase = 72;
                return;
            }
            T.held = T.wait = 0;
            T.phase = 53;
            return;
        case 72: // what the test put along the streets goes
            for (std::size_t i = edit_spline_attachments.size(); i-- > 0;)
                if (i < edit_spline_attachments.size() && T.posts.count(edit_spline_attachments[i].att.instance_id)) purge_spline_attachment_entry(i);
            for (auto& t : world.tiles_mut()) mark_tile_dirty(t.grid_x, t.grid_y);
            begin_save_job();
            T.wait = 0;
            T.phase = 73;
            return;
        case 73: {
            if (!settled()) return;
            for (auto& [k, v] : T.all0)
                if (k.rfind("spline ", 0) == 0)
                    for (auto& s : v) s.posts = 0;
            std::size_t own = 0; // (of the map itself)
            for (const auto& e : edit_spline_attachments) own += e.parent_spline_id > 0;
            if (own == 0) etg_say_all("along taken away", false);
            return finish();
        }
        default: return;
        }
    };
