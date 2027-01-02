    // ---------------------------------------------------------------------------------------------------------------
    // Herramientas > Asistente: a request in words (omsi/map_assistant.hpp) becomes a fixed set of changes made with what
    // the editor has already. First what it comes to is counted and shown, in the window and as marks on the map; only
    // "Aplicar" changes anything, and one Ctrl+Z takes all of it back.
    //   Every order goes through assistant::limit, and no order puts or takes away more than assistant::kMost things.
    // ---------------------------------------------------------------------------------------------------------------
    namespace asst = omsi::assistant;
    struct AssistantState {
        std::vector<std::string> lines; // what would change
        std::string note;
        bool examples = true;
        // the plan
        std::vector<map::MapObjectInst> put; // without their ids
        std::vector<std::int32_t> gone;
        struct Stop {
            StreetTools::Spot at;
            int kind = 0;
            std::string name;
            float x = 0.f, y = 0.f, z = 0.f;
        };
        std::vector<Stop> stops;
        int ways = -1; // 0 one way, 2 both
        bool bump = false;
        StreetTools::Spot bump_at;
        std::vector<std::int32_t> streets; // of the ways
        // what only a connected AI asks for (mod_assistant_mcp)
        std::vector<map::MapObjectInst> moves; // as they will be
        std::vector<std::int32_t> streets_gone;
        struct Draw {
            std::vector<std::array<float, 2>> at;
            std::filesystem::path sli;
        };
        std::optional<Draw> draw;
        std::optional<asst::GroundShape> ground;
        struct Paint {
            std::vector<std::array<float, 2>> at;
            float radius = 0.f;
            int layer = 0;
            bool erase = false;
        };
        std::optional<Paint> paint;
        struct Ride { // a vehicle to drive: nothing of the map changes
            enum class What { put, line, itself, hand_back, pause, go_on, leave, remove } what = What::put;
            std::string file;         // put; line: "" the one there is
            std::array<float, 3> at{}; // x, y, heading
            std::optional<omsi::duty::Choice> trip;
            bool itself = false; // put, line: it drives itself afterwards
        };
        std::optional<Ride> ride;
        int steps = 0; // to undo (< 0) or to do again
        bool save = false;
        std::function<std::string()> extra; // what is done first, outside the map (mod_mcp_more): files of one's own; says what came of it
        bool foreign = false; // it was not the person who asked
        bool ask = true;      // (of that) it waits for the person
        int decided = 0;      // what became of that: 1 done, -1 no
        std::vector<std::int32_t> made, made_streets;
        // instead of what is chosen, of the middle of the view and of the catalogue
        std::vector<std::int32_t> only_streets;
        std::optional<std::array<float, 2>> at;
        std::filesystem::path file;
        std::array<std::size_t, 2> undo_was{}; // what it was made for: something changed since, another plan
        // a model of the person's own, being asked
        struct Thinking {
            std::atomic<bool> done{false};
            asst::ModelSaid said;
        };
        std::shared_ptr<Thinking> thinking;
        std::string typed;
        // while the things are being put
        bool placing = false;
        std::size_t next = 0, undo_n = 0;
        int stepping = 0; // steps still to be undone (< 0) or done again
        // what an object is, by its file
        std::unordered_map<std::wstring, int> kinds;
        std::unordered_map<std::wstring, bool> stop_signs, crossings;
    } as_;
    struct AssistantModel {
        std::filesystem::path sco;
        int n = 1;     // how often the map has it
        int front = 1; // assistant::Body::front
    };
    auto as_root = [&]() { return cfg.omsi_root.empty() ? cfg.global.root : cfg.omsi_root; };
    auto as_forget = [&]() { // the plan, not what is known of the files
        as_.lines.clear(), as_.put.clear(), as_.gone.clear(), as_.stops.clear(), as_.streets.clear();
        as_.ways = -1, as_.bump = false;
        as_.moves.clear(), as_.streets_gone.clear(), as_.draw.reset(), as_.steps = 0, as_.save = false;
        as_.ground.reset(), as_.paint.reset(), as_.ride.reset(), as_.extra = nullptr;
        as_.only_streets.clear(), as_.at.reset(), as_.file.clear();
        if (as_.foreign) as_.foreign = false, as_.decided = -1;
    };
    auto as_undo_now = [&]() { return std::array<std::size_t, 2>{undo_pushed, undo_stack.size()}; };
    auto as_still_there = [&]() { // (the view went far away meanwhile: what is not loaded would be lost, or not found)
        const auto here = [&](float x, float y) { return find_tile_mut_xy(x, y) != nullptr; };
        const auto all_here = [&](const auto& line) { return std::all_of(line.begin(), line.end(), [&](const auto& p) { return here(p[0], p[1]); }); };
        std::unordered_set<std::int32_t> ob, sp;
        for (const auto& o : edit_objects) ob.insert(o.id);
        for (const auto& s : edit_splines) sp.insert(s.id);
        return std::all_of(as_.gone.begin(), as_.gone.end(), [&](auto id) { return ob.count(id) != 0; }) &&
               std::all_of(as_.streets.begin(), as_.streets.end(), [&](auto id) { return sp.count(id) != 0; }) &&
               std::all_of(as_.streets_gone.begin(), as_.streets_gone.end(), [&](auto id) { return sp.count(id) != 0; }) &&
               std::all_of(as_.stops.begin(), as_.stops.end(), [&](const auto& s) { return sp.count(s.at.id) != 0; }) && (!as_.bump || sp.count(as_.bump_at.id) != 0) &&
               std::all_of(as_.moves.begin(), as_.moves.end(), [&](const auto& o) { return ob.count(o.id) != 0 && here(o.position.x, o.position.y); }) &&
               std::all_of(as_.put.begin(), as_.put.end(), [&](const auto& o) { return here(o.position.x, o.position.y); }) &&
               (!as_.draw || all_here(as_.draw->at)) && (!as_.ground || all_here(as_.ground->at)) && (!as_.paint || all_here(as_.paint->at));
    };
    const auto as_has_plan = [&]() {
        return !as_.put.empty() || !as_.gone.empty() || !as_.stops.empty() || as_.ways >= 0 || as_.bump || !as_.moves.empty() || !as_.streets_gone.empty() || as_.draw || as_.steps != 0 || as_.save ||
               as_.ground || as_.paint || as_.ride || as_.extra;
    };
    const auto as_name = [](asst::Thing t) {
        using omsi::ui::i18n::tr_lit;
        switch (t) {
        case asst::Thing::tree: return tr_lit("árboles");
        case asst::Thing::lamp: return tr_lit("farolas");
        case asst::Thing::house: return tr_lit("casas");
        case asst::Thing::bench: return tr_lit("bancos");
        case asst::Thing::bin: return tr_lit("tachos de basura");
        default: return tr_lit("el objeto del catálogo");
        }
    };
    auto as_is = [&](const map::MapObjectInst& o, asst::Thing t) {
        const auto [it, fresh] = as_.kinds.try_emplace(o.sco_path.native(), -1);
        if (fresh) {
            auto p = routegen::object_path(as_root(), o.sco_path);
            it->second = routegen::object_kind(p.empty() ? omsi::path_utf8(o.sco_path) : p, !o.tree_texture.empty());
        }
        using K = routegen::ObjectKind;
        const auto k = static_cast<K>(it->second);
        switch (t) {
        case asst::Thing::tree: return k == K::tree && o.tree_height >= 3.5f; // (not the undergrowth)
        case asst::Thing::lamp: return k == K::lamp;
        case asst::Thing::house: return k == K::house;
        case asst::Thing::bench: return k == K::bench;
        case asst::Thing::bin: return k == K::bin;
        default: return false;
        }
    };
    auto as_is_stop = [&](const map::MapObjectInst& o) {
        const auto [it, fresh] = as_.stop_signs.try_emplace(o.sco_path.native(), false);
        if (fresh)
            if (const auto* sc = sco::load_sco(o.sco_path)) it->second = sc->special == sco::ScoSpecial::Busstop;
        return it->second;
    };
    // "Here": what is chosen, or the middle of the view
    auto as_centre = [&]() { return as_.at ? *as_.at : std::array<float, 2>{camera.target_x, camera.target_y}; };
    auto as_spot = [&]() -> std::array<float, 3> {
        if (as_.at) return {(*as_.at)[0], (*as_.at)[1], sample_terrain_editor_xy((*as_.at)[0], (*as_.at)[1])};
        if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()) {
            const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
            return {o.position.x, o.position.y, st_height(o)};
        }
        if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
            const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
            const auto e = spline::evaluate_spline(s, (std::clamp)(street_along(s, camera.target_x, camera.target_y), 0.f, static_cast<float>(s.length)));
            return {e.x, e.y, e.z};
        }
        return {camera.target_x, camera.target_y, camera.target_z};
    };
    // "This street": the ones chosen; one alone, or the nearest when none is, as far as its crossings
    auto as_streets = [&]() {
        std::vector<std::int32_t> ids = as_.only_streets;
        const bool given = !ids.empty();
        for (const int i : given ? std::vector<int>{} : row_splines())
            if (const auto& s = edit_splines[static_cast<std::size_t>(i)]; lc_has_cars(s)) ids.push_back(s.id);
        if (ids.empty()) {
            StreetTools::Spot at;
            const auto p = as_spot();
            if (st_street_at(p[0], p[1], 60.f, at)) ids.push_back(at.id);
        }
        if (ids.size() == 1 && !given) ids = st_run(ids, 1);
        const std::unordered_set<std::int32_t> in(ids.begin(), ids.end());
        std::vector<int> v;
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (in.count(edit_splines[i].id)) v.push_back(static_cast<int>(i));
        return v;
    };
    auto as_ways_near = [&](float x, float y, float reach) {
        std::vector<asst::Way> v;
        for (const auto& s : edit_splines)
            if (std::fabs(s.position.x - x) < reach + s.length && std::fabs(s.position.y - y) < reach + s.length)
                if (auto w = asst::way_of(s)) v.push_back(std::move(*w));
        for (const auto& o : edit_objects) { // (crossings, humps)
            if (std::fabs(o.position.x - x) > reach + 60.f || std::fabs(o.position.y - y) > reach + 60.f) continue;
            const auto [it, fresh] = as_.crossings.try_emplace(o.sco_path.native(), false);
            if (fresh)
                if (const auto* sc = sco::load_sco(o.sco_path)) it->second = std::any_of(sc->paths.begin(), sc->paths.end(), [](const auto& p) { return p.type == 0; });
            if (!it->second) continue;
            if (const auto* sc = sco::load_sco(o.sco_path))
                for (auto& w : asst::ways_through(*sc, o.position.x, o.position.y, o.rotation_deg.x)) v.push_back(std::move(w));
        }
        return v;
    };
    auto as_standing = [&](float x, float y, float reach) { // what is there already
        std::vector<asst::Standing> v;
        std::unordered_map<std::int32_t, std::size_t> big; // (houses: how big their model is)
        const std::unordered_set<std::int32_t> gone(as_.gone.begin(), as_.gone.end()); // (an order before this one)
        for (const auto& o : edit_objects) {
            if (std::fabs(o.position.x - x) > reach + 20.f || std::fabs(o.position.y - y) > reach + 20.f || gone.count(o.id)) continue;
            if (as_is(o, asst::Thing::house)) big.emplace(o.id, v.size());
            v.push_back({o.position.x, o.position.y, as_is(o, asst::Thing::tree) ? 0.8f : 0.4f});
        }
        if (!big.empty())
            for (const auto& sp : scene_places)
                if (const auto it = big.find(sp.object_id); sp.alive && it != big.end()) v[it->second].r = (std::clamp)((std::max)(v[it->second].r, sp.half_xy * 0.75f), 3.f, 16.f);
        for (const auto& o : as_.put) v.push_back({o.position.x, o.position.y, 0.8f});
        return v;
    };
    // Which .sco to put: those the map has most of, and which way they look from their streets; without any, what every OMSI has
    auto as_models = [&](asst::Thing t) {
        namespace fs = std::filesystem;
        std::vector<AssistantModel> v;
        if (!as_.file.empty()) {
            v.push_back({as_.file, 1, 2});
        } else if (t == asst::Thing::chosen) {
            if (const auto c = panel.catalog_selected_path(); c.extension() == ".sco") v.push_back({c, 1, 2});
        } else {
            std::unordered_map<std::wstring, int> n;
            for (const auto& o : edit_objects)
                if (as_is(o, t)) ++n[o.sco_path.native()];
            for (const auto& [p, k] : n) v.push_back({fs::path(p), k, 0});
            std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.n != b.n ? a.n > b.n : a.sco < b.sco; });
            if (v.size() > 6) v.resize(6);
        }
        using K = routegen::ObjectKind;
        const K kind = t == asst::Thing::tree ? K::tree : t == asst::Thing::lamp ? K::lamp : t == asst::Thing::bench ? K::bench : t == asst::Thing::bin ? K::bin : K::house;
        for (auto& m : v) {
            int votes[4]{}, asked = 0;
            for (const auto& o : edit_objects) {
                if (asked >= 10) break;
                StreetTools::Spot at;
                if (o.sco_path != m.sco || (++asked, !st_street_at(o.position.x, o.position.y, 40.f, at))) continue;
                const float h = o.rotation_deg.x * 0.0174532925f, dx = at.x - o.position.x, dy = at.y - o.position.y;
                const float lx = dx * std::cos(h) - dy * std::sin(h), ly = dx * std::sin(h) + dy * std::cos(h); // (in its own frame)
                ++votes[std::fabs(lx) > std::fabs(ly) ? (lx > 0.f ? 0 : 2) : (ly > 0.f ? 1 : 3)];
            }
            const int* best = std::max_element(votes, votes + 4);
            m.front = *best > 0 ? static_cast<int>(best - votes) : t == asst::Thing::chosen ? 2 : routegen::usual_face(kind);
        }
        if (!v.empty() || t == asst::Thing::chosen) return v;
        const auto have = [&](const fs::path& p, int front) {
            std::error_code ec;
            if (fs::is_regular_file(p, ec)) v.push_back({p, 1, front});
        };
        const auto so = as_root() / "Sceneryobjects";
        if (t == asst::Thing::tree)
            for (const char* n : {"01", "02", "03", "05", "07", "09"}) have(so / "Trees_MC" / (std::string("tree_medium_") + n + ".sco"), 1);
        else if (t == asst::Thing::house)
            for (const char* n : {"bw_row50s_03", "bw_row50s_04", "bw_row50s_06", "bw_row50s_07", "bw_row80s_04", "bw_row80s_07"}) have(so / "Buildings_MC" / (std::string(n) + ".sco"), 0);
        else if (t == asst::Thing::lamp)
            have(street::lamp_sco(cfg.omsi_root, 0), 2);
        return v;
    };
    // z: the world's height it stands at; none: on the ground
    auto as_add = [&](const std::filesystem::path& sco_file, float x, float y, std::optional<float> z, float yaw) {
        const auto* sc = sco::load_sco(sco_file);
        if (!sc || as_.put.size() >= static_cast<std::size_t>(asst::kMost)) return false;
        const bool own_height = sco::skip_terrain_add(*sc);
        map::MapObjectInst o{};
        o.sco_path = sco_file;
        o.position.x = x, o.position.y = y;
        o.position.z = z ? *z - terrain_add(own_height, x, y) : own_height ? terrain_add(false, x, y) : 0.f;
        o.rotation_deg.x = std::fmod(yaw + 720.f, 360.f);
        fill_sco_map_extras(o);
        as_.put.push_back(std::move(o));
        return true;
    };
    // Beside a street, side > 0 to its right: by the outer edge of its sidewalk (z: its height) or, without one, on the ground
    struct AssistantBeside {
        float x = 0.f, y = 0.f;
        std::optional<float> z;
    };
    auto as_beside = [&](const asst::Way& w, float along, int side) {
        const bool walk = side > 0 ? w.er - w.r > 1.2f : w.l - w.el > 1.2f;
        const float lat = side > 0 ? w.er + (walk ? -0.6f : 1.5f) : w.el - (walk ? -0.6f : 1.5f);
        const auto e = street::edges(*spline::load_sli_shared(w.s.sli_path));
        const auto p = spline::evaluate_spline(w.s, along, w.s.mirror ? -lat : lat, (side > 0) != static_cast<bool>(w.s.mirror) ? e.zr : e.zl);
        AssistantBeside b;
        b.x = p.x, b.y = p.y;
        if (walk) b.z = p.z;
        return b;
    };
    // The places along those streets. Left and right are those of whoever looks at the screen.
    auto as_row_places = [&](const std::vector<int>& which, asst::Side side, float every) {
        const auto keep = row_obj; // (the places come from "Objetos en fila")
        const auto rows = [&](int how) {
            row_obj = {};
            row_obj.side = how;
            row_obj.spacing = every;
            row_obj.first = (std::min)(every * 0.5f, 6.f);
            row_compute(which);
            return row_obj.at;
        };
        std::vector<RowObjectsState::At> v;
        if (side == asst::Side::left || side == asst::Side::right) {
            auto l = rows(0), r = rows(1);
            float ex = 0.f, ey = 0.f, ez = 0.f, best = 1e9f, yaw = 0.f;
            camera.eye_position(ex, ey, ez);
            for (const auto& p : r)
                if (const float d = std::hypot(p.x - camera.target_x, p.y - camera.target_y); d < best) best = d, yaw = p.yaw;
            // (one of the row's right has the street on its own left: it lies towards yaw + 90)
            const float h = yaw * 0.0174532925f, rx = camera.target_y - ey, ry = -(camera.target_x - ex);
            const bool turned = std::cos(h) * rx - std::sin(h) * ry < 0.f;
            v = (side == asst::Side::right) != turned ? std::move(r) : std::move(l);
        } else {
            v = rows(side == asst::Side::turns ? 3 : 2);
        }
        row_obj = keep;
        return v;
    };
    auto as_pick = [](const std::vector<AssistantModel>& v, std::mt19937& rng) -> const AssistantModel& { // as often as the map has each
        int all = 0;
        for (const auto& m : v) all += m.n;
        int k = static_cast<int>(rng() % static_cast<unsigned>((std::max)(1, all)));
        for (const auto& m : v)
            if ((k -= m.n) < 0) return m;
        return v.back();
    };
    auto as_bodies = [&](const std::vector<AssistantModel>& v) {
        std::vector<asst::Body> b;
        for (const auto& m : v)
            if (auto q = asst::body_of(m.sco, as_root(), m.front)) b.push_back(std::move(*q));
        return b;
    };
    const auto as_side_text = [](asst::Side s) {
        using omsi::ui::i18n::tr_lit;
        return s == asst::Side::left ? tr_lit("A la izquierda de la calle") : s == asst::Side::right ? tr_lit("A la derecha de la calle") : s == asst::Side::turns ? tr_lit("De un lado y del otro de la calle, alternados") : tr_lit("A los dos lados de la calle");
    };
    const auto as_none_of = [&](asst::Thing t) -> const char* {
        using omsi::ui::i18n::tr_lit;
        return t == asst::Thing::chosen ? tr_lit("En el catálogo no hay un .sco elegido") : tr_lit("El mapa no tiene ninguno para copiar. Elegí uno en el catálogo y pedí «este objeto».");
    };
    auto as_count_line = [&](const char* what, const char* name, std::size_t n) { as_.lines.push_back(std::string(what) + ": " + name + " × " + std::to_string(n)); };
    auto as_models_line = [&](std::size_t from) { // which .sco
        std::vector<std::string> names;
        for (std::size_t i = from; i < as_.put.size(); ++i)
            if (auto n = omsi::path_utf8(as_.put[i].sco_path.filename()); std::find(names.begin(), names.end(), n) == names.end()) names.push_back(std::move(n));
        std::string s;
        for (std::size_t i = 0; i < names.size() && i < 4; ++i) s += (i ? ", " : "") + names[i];
        if (names.size() > 4) s += "…";
        as_.lines.push_back(s);
    };

    // Each of these adds to the plan; what they return is why not ("": done).
    auto as_plan_row = [&](const asst::Order& q) -> std::string {
        using omsi::ui::i18n::tr_lit;
        const auto which = as_streets();
        if (which.empty()) return tr_lit("No hay ninguna calle cerca. Elegí una en el mapa o acercate a ella.");
        const auto models = as_models(q.thing);
        if (models.empty()) return as_none_of(q.thing);
        const bool house = q.thing == asst::Thing::house;
        const asst::Side side = q.side != asst::Side::unsaid ? q.side : house || q.thing == asst::Thing::tree || q.thing == asst::Thing::chosen ? asst::Side::both : asst::Side::turns;
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, len = 0.f;
        for (const int i : which) {
            const auto& s = edit_splines[static_cast<std::size_t>(i)];
            len += s.length;
            for (const float t : {0.f, 0.5f, 1.f}) {
                const auto e = spline::evaluate_spline(s, s.length * t);
                x0 = (std::min)(x0, static_cast<float>(e.x)), x1 = (std::max)(x1, static_cast<float>(e.x)), y0 = (std::min)(y0, static_cast<float>(e.y)), y1 = (std::max)(y1, static_cast<float>(e.y));
            }
        }
        const float mx = 0.5f * (x0 + x1), my = 0.5f * (y0 + y1), reach = 0.5f * (std::max)(x1 - x0, y1 - y0) + 60.f;
        const auto ways = as_ways_near(mx, my, reach);
        const auto there = as_standing(mx, my, reach);
        const std::size_t from = as_.put.size();
        std::mt19937 rng(static_cast<unsigned>(edit_objects.size() + from));
        const int most = q.many > 0 ? q.many : house ? 120 : asst::kMost;
        float every = 0.f;
        if (house) {
            const auto bodies = as_bodies(models);
            if (bodies.empty()) return as_none_of(q.thing);
            std::vector<RowObjectsState::At> mark; // (which side of each street is the one asked for)
            if (side == asst::Side::left || side == asst::Side::right) mark = as_row_places(which, side, 6.f);
            std::vector<std::pair<std::size_t, int>> fronts;
            for (std::size_t w = 0; w < ways.size(); ++w) {
                if (std::none_of(which.begin(), which.end(), [&](int i) { return edit_splines[static_cast<std::size_t>(i)].id == ways[w].s.id; })) continue;
                int votes = 0;
                for (const auto& p : mark) {
                    const float a = street_along(ways[w].s, p.x, p.y);
                    if (a < 0.f || a > ways[w].s.length) continue;
                    const auto e = spline::evaluate_spline(ways[w].s, a);
                    if (std::hypot(p.x - e.x, p.y - e.y) < 40.f) votes += (p.x - e.x) * std::cos(e.heading_rad) - (p.y - e.y) * std::sin(e.heading_rad) > 0.f ? 1 : -1;
                }
                if (mark.empty()) fronts.push_back({w, -1}), fronts.push_back({w, 1});
                else if (votes != 0) fronts.push_back({w, votes > 0 ? 1 : -1});
            }
            for (const auto& p : asst::houses(ways, fronts, bodies, there, std::nullopt, most, rng())) as_add(bodies[p.what].sco, p.x, p.y, std::nullopt, p.yaw);
        } else {
            const float usual = q.thing == asst::Thing::tree ? 12.f : q.thing == asst::Thing::lamp ? 28.f : q.thing == asst::Thing::bench ? 40.f : q.thing == asst::Thing::bin ? 60.f : 15.f;
            every = q.every > 0.f ? q.every : q.many > 0 ? (std::clamp)(len * (side == asst::Side::both ? 2.f : 1.f) / static_cast<float>(q.many), 2.f, 200.f) : usual;
            std::vector<const asst::Way*> mine;
            for (const auto& w : ways)
                if (std::any_of(which.begin(), which.end(), [&](int i) { return edit_splines[static_cast<std::size_t>(i)].id == w.s.id; })) mine.push_back(&w);
            for (const auto& p : as_row_places(which, side, every)) {
                if (as_.put.size() - from >= static_cast<std::size_t>(most)) break;
                const asst::Way* w = nullptr; // whose place it is, and where along it
                float along = 0.f, near_ = 1e9f;
                int sd = 1;
                for (const auto* k : mine) {
                    const float a = street_along(k->s, p.x, p.y);
                    if (a < -0.5f || a > k->s.length + 0.5f) continue;
                    const auto e = spline::evaluate_spline(k->s, (std::clamp)(a, 0.f, static_cast<float>(k->s.length)));
                    const float d = std::hypot(p.x - e.x, p.y - e.y);
                    if (d >= near_) continue;
                    near_ = d, w = k, along = (std::clamp)(a, 0.f, static_cast<float>(k->s.length));
                    sd = (p.x - e.x) * std::cos(e.heading_rad) - (p.y - e.y) * std::sin(e.heading_rad) > 0.f ? 1 : -1;
                }
                if (!w) continue;
                const auto b = as_beside(*w, along, sd);
                if (asst::on_way(ways, b.x, b.y, 0.2f, false) || asst::taken(there, b.x, b.y, q.thing == asst::Thing::tree ? 1.2f : 0.4f)) continue;
                const auto& m = as_pick(models, rng);
                as_add(m.sco, b.x, b.y, b.z, asst::facing(p.yaw - 90.f, m.front)); // (p.yaw: the street on its left)
            }
        }
        const std::size_t n = as_.put.size() - from;
        if (n == 0) return tr_lit("No hay lugar libre ahí.");
        as_count_line(tr_lit("Poner"), as_name(q.thing), n);
        as_.lines.push_back(as_side_text(side));
        if (every > 0.f) {
            char b[96];
            std::snprintf(b, sizeof b, tr_lit("Uno cada %.0f m"), static_cast<double>(every));
            as_.lines.push_back(b);
        }
        as_models_line(from);
        return {};
    };
    auto as_plan_fill = [&](const asst::Order& q) -> std::string {
        using omsi::ui::i18n::tr_lit;
        const auto models = as_models(q.thing);
        if (models.empty()) return as_none_of(q.thing);
        const bool house = q.thing == asst::Thing::house;
        asst::Block in{as_centre()[0], as_centre()[1], 0.f};
        in.reach = q.around > 0.f ? q.around : house ? 90.f : q.where == asst::Where::here && q.many > 0 ? (std::clamp)(6.f * std::sqrt(static_cast<float>(q.many)), 10.f, 60.f) : 60.f;
        const auto ways = as_ways_near(in.x, in.y, in.reach + 60.f);
        if (asst::on_way(ways, in.x, in.y, 0.f, true)) return tr_lit("El centro de la vista está sobre una calle. Movelo al medio de la manzana y pedilo de nuevo.");
        const auto there = as_standing(in.x, in.y, in.reach);
        const std::size_t from = as_.put.size();
        std::mt19937 rng(static_cast<unsigned>(edit_objects.size() + from));
        const int most = q.many > 0 ? q.many : house ? 80 : 150;
        if (house) {
            const auto bodies = as_bodies(models);
            if (bodies.empty()) return as_none_of(q.thing);
            if (ways.empty()) return tr_lit("No hay ninguna calle cerca. Elegí una en el mapa o acercate a ella.");
            std::vector<std::pair<std::size_t, int>> fronts;
            for (std::size_t w = 0; w < ways.size(); ++w) fronts.push_back({w, -1}), fronts.push_back({w, 1});
            for (const auto& p : asst::houses(ways, fronts, bodies, there, in, most, rng())) as_add(bodies[p.what].sco, p.x, p.y, std::nullopt, p.yaw);
        } else {
            const float step = q.every > 0.f ? q.every : q.thing == asst::Thing::tree ? 7.f : 14.f;
            for (const auto& p : asst::scattered(ways, there, in, step, most, rng())) as_add(as_pick(models, rng).sco, p.x, p.y, std::nullopt, p.yaw);
        }
        const std::size_t n = as_.put.size() - from;
        if (n == 0) return tr_lit("No hay lugar libre ahí.");
        as_count_line(tr_lit("Poner"), as_name(q.thing), n);
        as_.lines.push_back(tr_lit("En la manzana del centro de la vista"));
        as_models_line(from);
        return {};
    };
    auto as_plan_one = [&](const asst::Order& q) -> std::string {
        using omsi::ui::i18n::tr_lit;
        const auto models = as_models(q.thing);
        if (models.empty()) return as_none_of(q.thing);
        std::mt19937 rng(static_cast<unsigned>(edit_objects.size()));
        const auto& m = as_pick(models, rng);
        const auto p = as_spot();
        float x = p[0], y = p[1], yaw = 0.f;
        std::optional<float> z;
        StreetTools::Spot at;
        if (st_street_at(x, y, 40.f, at)) {
            const auto* s = st_find(at.id);
            if (const auto w = s ? asst::way_of(*s) : std::nullopt) {
                const auto e = spline::evaluate_spline(*s, at.along);
                const float right = (x - e.x) * std::cos(e.heading_rad) - (y - e.y) * std::sin(e.heading_rad);
                if (right > w->l - 0.3f && right < w->r + 0.3f) { // (not in the middle of the road: beside it)
                    const auto b = as_beside(*w, at.along, at.side);
                    x = b.x, y = b.y, z = b.z;
                }
                yaw = asst::facing(std::atan2(e.x - x, e.y - y) * 57.2957795f, m.front);
            }
        }
        if (!as_add(m.sco, x, y, z, yaw)) return tr_lit("No hay lugar libre ahí.");
        as_count_line(tr_lit("Poner"), as_name(q.thing), 1);
        as_.lines.push_back(tr_lit("En el lugar marcado en el mapa"));
        as_models_line(as_.put.size() - 1);
        return {};
    };
    auto as_plan_stop = [&](const asst::Order& q) -> std::string {
        using omsi::ui::i18n::tr_lit;
        const auto p = as_spot();
        AssistantState::Stop s;
        if (!st_street_at(p[0], p[1], 40.f, s.at)) return tr_lit("No hay ninguna calle cerca. Elegí una en el mapa o acercate a ella.");
        s.kind = q.shelter ? 1 : 0;
        s.name = q.text;
        if (s.name.empty())
            s.name = std::string(tr_lit("Parada")) + " " + std::to_string(1 + as_.stops.size() + static_cast<std::size_t>(std::count_if(edit_objects.begin(), edit_objects.end(), as_is_stop)));
        const auto* street = st_find(s.at.id);
        const auto w = street ? asst::way_of(*street) : std::nullopt;
        if (!w) return tr_lit("No hay ninguna calle cerca. Elegí una en el mapa o acercate a ella.");
        const float lat = s.at.side > 0 ? w->r + 0.6f : w->l - 0.6f;
        const auto e = spline::evaluate_spline(*street, s.at.along, street->mirror ? -lat : lat);
        s.x = e.x, s.y = e.y, s.z = e.z;
        as_count_line(tr_lit("Poner"), s.kind == 1 ? tr_lit("parada con refugio") : tr_lit("parada"), 1);
        as_.lines.push_back("«" + s.name + "»");
        as_.lines.push_back(tr_lit("En el lugar marcado en el mapa"));
        as_.stops.push_back(std::move(s));
        return {};
    };
    auto as_plan_remove = [&](const asst::Order& q) -> std::string {
        using omsi::ui::i18n::tr_lit;
        std::vector<std::pair<float, std::int32_t>> v;
        const char* where = nullptr;
        int runs = 0; // (one of a run along a street: all of it is one thing in the map's file)
        const auto add = [&](const map::MapObjectInst& o, float d) {
            if (const auto it = spline_attach_obj_to_entry.find(o.id); it != spline_attach_obj_to_entry.end() && it->second < edit_spline_attachments.size() && edit_spline_attachments[it->second].att.is_repeater) ++runs;
            else v.push_back({d, o.id});
        };
        if (q.where == asst::Where::selected) {
            std::unordered_set<int> in(group_sel_obj.begin(), group_sel_obj.end());
            if (selected_object >= 0) in.insert(selected_object);
            for (const int i : in)
                if (i >= 0 && static_cast<std::size_t>(i) < edit_objects.size())
                    if (const auto& o = edit_objects[static_cast<std::size_t>(i)]; q.thing == asst::Thing::none || as_is(o, q.thing)) add(o, 0.f);
            where = tr_lit("De lo que está elegido en el mapa");
        } else if (q.where == asst::Where::street) {
            const float beyond = q.thing == asst::Thing::house ? 25.f : 6.f;
            std::vector<asst::Way> ways;
            for (const int i : as_streets())
                if (auto w = asst::way_of(edit_splines[static_cast<std::size_t>(i)])) ways.push_back(std::move(*w));
            if (ways.empty()) return tr_lit("No hay ninguna calle cerca. Elegí una en el mapa o acercate a ella.");
            for (const auto& o : edit_objects)
                if (as_is(o, q.thing) && asst::on_way(ways, o.position.x, o.position.y, beyond, true)) add(o, std::hypot(o.position.x - camera.target_x, o.position.y - camera.target_y));
            where = tr_lit("De la calle y sus costados");
        } else {
            const bool block = q.where == asst::Where::block;
            const auto p = block ? std::array<float, 3>{as_centre()[0], as_centre()[1], 0.f} : as_spot();
            const float reach = q.around > 0.f ? q.around : block ? 90.f : 50.f;
            const auto ways = block ? as_ways_near(p[0], p[1], reach) : std::vector<asst::Way>{};
            if (block && asst::on_way(ways, p[0], p[1], 0.f, true)) return tr_lit("El centro de la vista está sobre una calle. Movelo al medio de la manzana y pedilo de nuevo.");
            for (const auto& o : edit_objects) {
                const float d = std::hypot(o.position.x - p[0], o.position.y - p[1]);
                if (d <= reach && as_is(o, q.thing) && (!block || asst::same_block(ways, p[0], p[1], o.position.x, o.position.y))) add(o, d);
            }
            where = block ? tr_lit("En la manzana del centro de la vista") : nullptr;
            if (!where) {
                static char s_near[96];
                std::snprintf(s_near, sizeof s_near, tr_lit("En un radio de %.0f m"), static_cast<double>(reach));
                where = s_near;
            }
        }
        std::sort(v.begin(), v.end());
        const std::size_t most = static_cast<std::size_t>(q.many > 0 ? q.many : asst::kMost), all = v.size();
        if (v.size() > most) v.resize(most); // (the nearest)
        char left[200];
        std::snprintf(left, sizeof left, tr_lit("%d más se dejan: son parte de una serie a lo largo de una calle"), runs);
        if (v.empty()) return runs ? left : tr_lit("No encontré nada de eso ahí.");
        for (const auto& [d, id] : v)
            if (std::find(as_.gone.begin(), as_.gone.end(), id) == as_.gone.end()) as_.gone.push_back(id);
        as_count_line(tr_lit("Borrar"), q.thing == asst::Thing::none ? tr_lit("objetos") : as_name(q.thing), v.size());
        as_.lines.push_back(where);
        if (runs) as_.lines.push_back(left);
        if (all > most && q.many == 0) as_.lines.push_back(tr_lit("Hay más: van los más cercanos. Pedilo de nuevo para seguir."));
        return {};
    };
    auto as_plan_clean = [&]() -> std::string { // the same .sco twice on the same place, turned alike
        using omsi::ui::i18n::tr_lit;
        std::unordered_set<std::int32_t> held; // what others hang on, and what hangs on others
        for (const auto& a : edit_attachments) held.insert(a.parent_id), held.insert(a.child_id);
        for (const auto& o : edit_objects)
            if (o.varparent_id != 0 || spline_attach_obj_to_entry.count(o.id)) held.insert(o.varparent_id), held.insert(o.id);
        std::vector<const map::MapObjectInst*> v;
        for (const auto& o : edit_objects) v.push_back(&o);
        std::sort(v.begin(), v.end(), [](const auto* a, const auto* b) {
            if (const int c = a->sco_path.native().compare(b->sco_path.native()); c != 0) return c < 0;
            return a->position.x != b->position.x ? a->position.x < b->position.x : a->id < b->id;
        });
        std::unordered_set<std::int32_t> gone;
        int kept = 0;
        for (std::size_t i = 0; i < v.size(); ++i) {
            const auto& a = *v[i];
            if (gone.count(a.id)) continue;
            for (std::size_t k = i + 1; k < v.size(); ++k) {
                const auto& b = *v[k];
                if (b.position.x - a.position.x > 0.1f || b.sco_path != a.sco_path) break;
                if (gone.count(b.id) || std::fabs(b.position.y - a.position.y) > 0.1f || std::fabs(b.position.z - a.position.z) > 0.1f || std::fabs(street_wrap(b.rotation_deg.x - a.rotation_deg.x)) > 1.f ||
                    std::fabs(b.rotation_deg.y - a.rotation_deg.y) > 1.f || std::fabs(b.rotation_deg.z - a.rotation_deg.z) > 1.f || b.tree_texture != a.tree_texture)
                    continue;
                const auto* sc = sco::load_sco(b.sco_path);
                const bool named = sc && (sc->special == sco::ScoSpecial::Busstop || sc->special == sco::ScoSpecial::EntryPoint || sc->special == sco::ScoSpecial::TrafficLight || sc->special == sco::ScoSpecial::Signal);
                if (named || b.strings != a.strings || held.count(b.id)) ++kept; // (timetables and lights know these by their number)
                else if (gone.size() < static_cast<std::size_t>(asst::kMost)) gone.insert(b.id);
            }
        }
        if (gone.empty() && kept == 0) return tr_lit("No hay objetos repetidos en lo que está cargado.");
        char b[200];
        std::snprintf(b, sizeof b, tr_lit("%d más se dejan: son paradas, semáforos o tienen algo enganchado"), kept);
        if (gone.empty()) return b;
        as_.gone.insert(as_.gone.end(), gone.begin(), gone.end());
        as_count_line(tr_lit("Borrar"), tr_lit("objetos repetidos"), gone.size());
        as_.lines.push_back(tr_lit("De cada lugar queda uno. Sólo en la parte del mapa que está cargada."));
        if (kept) as_.lines.push_back(b);
        return {};
    };
    auto as_look = [&](float x, float y, float z, float away) { // (as teleport_camera_to_entrypoint, without the bus)
        camera_apply_silent = true;
        camera.target_x = x, camera.target_y = y, camera.target_z = camera.ground_z = z;
        camera.radius = away;
        camera.reset_mouse();
        camera_track_last = {x, y, z, camera.radius};
        camera_track_init = true;
        camera_apply_silent = false;
    };
    // Looks at a place by its name: the entry points of the whole map, and the stops and objects of what is loaded
    auto as_go = [&](const std::string& name) -> std::string {
        using omsi::ui::i18n::tr_lit;
        int best = 0;
        float near_ = 1e18f;
        const map::EntryPoint* ep = nullptr;
        const map::MapObjectInst* ob = nullptr;
        std::string what;
        const auto better = [&](int m, float x, float y) {
            const float d = std::hypot(x - camera.target_x, y - camera.target_y);
            if (m <= 0 || m < best || (m == best && d >= near_)) return false;
            return best = m, near_ = d, true;
        };
        for (const auto& e : cfg.global.entrypoints)
            if (better(asst::match(name, e.name), e.position.x - tile_ox, e.position.y - tile_oy)) ep = &e, what = e.name;
        std::unordered_map<std::wstring, int> files;
        for (const auto& o : edit_objects) {
            int m = 0;
            if (as_is_stop(o) && !o.strings.empty()) m = asst::match(name, o.strings[0]);
            if (m == 0) {
                const auto [it, fresh] = files.try_emplace(o.sco_path.native(), 0);
                if (fresh) it->second = (std::max)(0, asst::match(name, omsi::path_utf8(o.sco_path.stem())) - 3); // (a name given to a place says more than a file's)
                m = it->second;
            }
            if (better(m, o.position.x, o.position.y)) ep = nullptr, ob = &o, what = as_is_stop(o) && !o.strings.empty() && !o.strings[0].empty() ? o.strings[0] : omsi::path_utf8(o.sco_path.stem());
        }
        if (ep) {
            const auto e = *ep;
            teleport_camera_to_entrypoint(e, "assistant");
        } else if (ob) {
            as_look(ob->position.x, ob->position.y, st_height(*ob), (std::min)(camera.radius, 60.f));
        } else {
            return tr_lit("No lo encontré entre las entradas del mapa ni en lo que está cargado.");
        }
        as_.note = std::string(tr_lit("Estás en")) + " «" + what + "»";
        return {};
    };

    std::function<bool()> as_ask_model; // (mod_assistant_mcp: false when there is none)
    // Orders, one after the other, into the plan; "": done.
    auto as_plan = [&](const std::vector<asst::Order>& orders) -> std::string {
        using omsi::ui::i18n::tr_lit;
        for (const auto& given : orders) {
            auto q = given;
            if (!asst::limit(q)) continue;
            std::string why;
            switch (q.act) {
            case asst::Act::row: why = as_plan_row(q); break;
            case asst::Act::fill: why = as_plan_fill(q); break;
            case asst::Act::one: why = as_plan_one(q); break;
            case asst::Act::stop: why = as_plan_stop(q); break;
            case asst::Act::remove: why = as_plan_remove(q); break;
            case asst::Act::clean: why = as_plan_clean(); break;
            case asst::Act::one_way:
            case asst::Act::both_ways:
                for (const int i : as_streets()) as_.streets.push_back(edit_splines[static_cast<std::size_t>(i)].id);
                if (as_.streets.empty()) {
                    why = tr_lit("No hay ninguna calle cerca. Elegí una en el mapa o acercate a ella.");
                    break;
                }
                as_.ways = q.act == asst::Act::one_way ? 0 : 2;
                as_count_line(as_.ways == 0 ? tr_lit("Calles que pasan a mano única") : tr_lit("Calles que pasan a doble mano"), tr_lit("tramos"), as_.streets.size());
                break;
            case asst::Act::bump: {
                const auto p = as_spot();
                if (!st_street_at(p[0], p[1], 40.f, as_.bump_at)) {
                    why = tr_lit("No hay ninguna calle cerca. Elegí una en el mapa o acercate a ella.");
                    break;
                }
                as_.bump = true;
                as_count_line(tr_lit("Poner"), tr_lit("lomo de burro"), 1);
                as_.lines.push_back(tr_lit("En el lugar marcado en el mapa"));
                break;
            }
            default: break;
            }
            if (!why.empty()) return why; // (not half of what was asked for)
        }
        return {};
    };
    auto as_take = [&](const asst::Reading& r, bool first_try) {
        using omsi::ui::i18n::tr_lit;
        as_forget();
        as_.note.clear();
        as_.examples = false;
        const auto say = [&](const char* m, bool examples = false) { as_forget(), as_.note = m, as_.examples = examples; };
        if (r.orders.empty()) {
            log::info("assistant: not understood, why " + std::to_string(static_cast<int>(r.why)));
            if (first_try && r.why != asst::Why::negated && r.why != asst::Why::stops && r.why != asst::Why::empty && as_ask_model && as_ask_model()) return;
            switch (r.why) {
            case asst::Why::negated: return say(tr_lit("Eso dice qué no hacer, así que no preparé nada."));
            case asst::Why::thing: return say(tr_lit("¿Qué cosa? Conozco árboles, farolas, casas, bancos, tachos y paradas. Para otra, elegila en el catálogo y pedí «este objeto»."));
            case asst::Why::number: return say(tr_lit("¿Qué línea? Escribí también su número."));
            case asst::Why::place: return say(tr_lit("¿Adónde? Escribí también el nombre del lugar."));
            case asst::Why::stops: return say(tr_lit("Las paradas no las borro: los horarios las usan. Elegila en el mapa y apretá Supr."));
            default: return say(tr_lit("No entendí el pedido."), true);
            }
        }
        std::string b;
        for (const auto& q : r.orders) b += (b.empty() ? "" : " + ") + asst::brief(q);
        log::info("assistant: " + b);
        // what changes nothing is done at once
        const auto& first = r.orders.front();
        const auto alone = [](asst::Act a) {
            return a == asst::Act::help || a == asst::Act::go || a == asst::Act::line || a == asst::Act::undo || a == asst::Act::one_way || a == asst::Act::both_ways || a == asst::Act::bump;
        };
        if (r.orders.size() > 1 && std::any_of(r.orders.begin(), r.orders.end(), [&](const auto& q) { return alone(q.act); })) return say(tr_lit("Eso va en pedidos separados: escribilos de a uno."));
        switch (first.act) {
        case asst::Act::help: return say("", true);
        case asst::Act::undo: history_step_wanted = -1; return;
        case asst::Act::line:
            omsi::ui::map_hub::open_route_import_line(first.text);
            return say(tr_lit("Se abrió el generador con esa línea. Elegí ahí el país y el recorrido: hace un mapa nuevo, éste no cambia."));
        case asst::Act::go: {
            const auto why = as_go(first.text);
            if (!why.empty()) say(why.c_str());
            return;
        }
        default: break;
        }
        if (view_only) return say(tr_lit("El mapa está abierto sólo para mirar."));
        if (sa_pause_lists) return say(tr_lit("El mapa todavía se está cargando. Probá de nuevo en un momento.")); // (the loading worker has the lists: here they are empty)
        if (const auto why = as_plan(r.orders); !why.empty()) return say(why.c_str());
        if (!as_has_plan()) return say(tr_lit("No entendí el pedido."), true);
        as_.undo_was = as_undo_now();
    };
    auto as_ask = [&](const std::string& typed) {
        if (as_.placing || as_.thinking) return;
        as_.typed = typed;
        as_take(asst::read(typed), true);
    };
    auto as_model_tick = [&]() { // the model's answer, as if it had been read here
        if (!as_.thinking || !as_.thinking->done.load(std::memory_order_acquire)) return;
        const auto t = std::exchange(as_.thinking, nullptr);
        log::info("assistant: model " + (t->said.error.empty() ? std::to_string(t->said.reading.orders.size()) + " orders" : t->said.error));
        if (!t->said.error.empty()) {
            as_.note = std::string(omsi::ui::i18n::tr_lit("El modelo no contestó bien")) + " (" + t->said.error + ")";
            return;
        }
        as_take(t->said.reading, false);
    };

    // The objects of a plan that go (as "Supr" on a group)
    auto as_delete = [&](const std::vector<std::int32_t>& ids) {
        const std::unordered_set<std::int32_t> in(ids.begin(), ids.end());
        for (const auto id : ids) {
            if (map::remove_global_entrypoint_by_object_id(cfg.global, id)) {
                entrypoints_dirty = true;
                panel.set_entrypoints(cfg.global.entrypoints);
            }
            mark_editor_object_deleted(id);
            purge_path_rails_for_owner(id, true);
        }
        for (auto& sp : scene_places) {
            if (!in.count(sp.object_id)) continue;
            sp.alive = false;
            if (!sp.is_tree) renderer.set_chunk_visible(sp.chunk, false); // ([tree]: one chunk for many, made again without it)
        }
        std::erase_if(edit_objects, [&](const map::MapObjectInst& o) { return in.count(o.id) != 0; });
        std::erase_if(transient_objects, [&](const map::MapObjectInst& o) { return in.count(o.id) != 0; });
        for (auto& mk : end_markers)
            if (mk.from_object && in.count(mk.owner_id)) mk.alive = false, renderer.set_chunk_visible(mk.chunk, false);
        for (auto& tile : world.tiles_mut()) mark_tile_dirty(tile.grid_x, tile.grid_y);
    };
    auto as_delete_streets = [&](const std::vector<std::int32_t>& ids) {
        const std::unordered_set<std::int32_t> in(ids.begin(), ids.end());
        for (const auto& s : edit_splines)
            if (!in.count(s.id) && in.count(s.next_id)) mark_path_rails_dirty(s.id, false);
        for (const auto id : ids) {
            mark_editor_spline_deleted(id);
            purge_path_rails_for_owner(id, false);
            if (auto* g = find_spline_gpu(id)) {
                g->alive = false;
                for (const auto c : g->chunks) renderer.set_chunk_visible(c, false);
            }
        }
        for (auto* list : {&edit_splines, &transient_splines}) {
            for (auto& s : *list) {
                if (in.count(s.next_id)) s.next_id = 0;
                if (in.count(s.prev_id)) s.prev_id = 0;
            }
            std::erase_if(*list, [&](const map::SplineInst& s) { return in.count(s.id) != 0; });
        }
        for (auto& mk : end_markers)
            if (!mk.from_object && in.count(mk.owner_id)) mk.alive = false, renderer.set_chunk_visible(mk.chunk, false);
        group_sel_spl.clear(), group_sel_spl_ids.clear(), selected_spline = -1;
        if (selected_object >= static_cast<int>(edit_objects.size())) selected_object = -1; // (what hung on them went too)
        group_sel_obj.clear(), group_sel_obj_ids.clear();
        for (auto& tile : world.tiles_mut()) mark_tile_dirty(tile.grid_x, tile.grid_y);
    };
    auto as_change = [&](const std::vector<map::MapObjectInst>& to) { // moved, turned, another .sco in their place
        for (const auto& m : to) {
            auto* o = find_edit_obj_mut(m.id);
            if (!o) continue;
            const bool other = o->sco_path != m.sco_path;
            persist_editor_xy(o->position.x, o->position.y);
            *o = m;
            if (other) {
                for (auto& sp : scene_places)
                    if (sp.object_id == m.id && sp.alive) {
                        sp.alive = false;
                        if (!sp.is_tree) renderer.set_chunk_visible(sp.chunk, false);
                    }
                spawn_editor_object_gpu(*o);
            }
            sync_object_gpu(*o);
            upsert_transient_object(*o);
            persist_editor_xy(o->position.x, o->position.y);
            if (show_path_rails) mark_path_rails_dirty(m.id, true);
        }
    };
    // The ground along a line, over all the tiles it reaches: one step. False: nothing of it changes.
    auto as_shape = [&](const asst::GroundShape& g) {
        struct Was {
            float x, y, size;
            std::vector<float> h;
        };
        std::vector<Was> was;
        for (const auto& tf : terrain_fields)
            if (const auto& h = !tf.heights_base.empty() ? tf.heights_base : tf.heights; !h.empty()) was.push_back({tf.rel_x, tf.rel_y, tf.size_m, h});
        const auto before = [&](float x, float y) { // (past the last tile: as at its edge)
            const Was* best = nullptr;
            float bd = 1e9f;
            for (const auto& w : was) {
                const float d = (std::max)({w.x - x, x - w.x - w.size, w.y - y, y - w.y - w.size, 0.f});
                if (d < bd) bd = d, best = &w;
                if (d <= 0.f) break;
            }
            return best ? editor::sample_terrain_height(best->h, best->size, (std::clamp)(x - best->x, 0.f, best->size), (std::clamp)(y - best->y, 0.f, best->size)) : 0.f;
        };
        const float z0 = sample_terrain_editor_xy(camera.target_x, camera.target_y);
        std::shared_ptr<editor::TerrainRestampContext> ctx;
        for (auto& tf : terrain_fields) {
            auto h = !tf.heights_base.empty() ? tf.heights_base : tf.heights;
            if (!asst::shape_ground(h, tf.size_m, tf.rel_x, tf.rel_y, g, before)) continue;
            if (!ctx) push_terrain_undo("terrain_brush"), ctx = make_restamp_context();
            tf.heights_base = std::move(h);
            restamp_terrain_field_ctx(ctx, tf);
            terrain_dirty_tiles.insert(tile_key(tf.grid_x, tf.grid_y));
            ground_moving.insert(tile_key(tf.grid_x, tf.grid_y));
            mark_tile_dirty(tf.grid_x, tf.grid_y);
            refresh_terrain_gpu_from_memory(tf);
        }
        if (ctx && !bus_drive_active) camera.target_z += sample_terrain_editor_xy(camera.target_x, camera.target_y) - z0; // (or a new hill swallows the view)
        return ctx != nullptr;
    };
    // One of the map's ground textures along a line, as its brush does: one step
    auto as_paint = [&](const AssistantState::Paint& p) {
        bool pushed = false;
        std::vector<std::array<float, 2>> dabs;
        for (std::size_t i = 0; i + 1 < p.at.size(); ++i) {
            const float dx = p.at[i + 1][0] - p.at[i][0], dy = p.at[i + 1][1] - p.at[i][1];
            const int n = (std::max)(1, static_cast<int>(std::ceil(std::hypot(dx, dy) / (p.radius * 0.5f))));
            for (int k = 0; k < n; ++k) dabs.push_back({p.at[i][0] + dx * static_cast<float>(k) / static_cast<float>(n), p.at[i][1] + dy * static_cast<float>(k) / static_cast<float>(n)});
        }
        dabs.push_back(p.at.back());
        std::vector<std::array<std::int32_t, 2>> tiles; // (a tile loaded anew below moves them in the list)
        for (const auto& tf : terrain_fields) tiles.push_back({tf.grid_x, tf.grid_y});
        for (const auto& [gx, gy] : tiles) {
            const auto tf = std::find_if(terrain_fields.begin(), terrain_fields.end(), [&, gx = gx, gy = gy](const auto& t) { return t.grid_x == gx && t.grid_y == gy; });
            if (tf == terrain_fields.end() || (tf->heights.empty() && tf->heights_base.empty())) continue;
            const float x0 = tf->rel_x, y0 = tf->rel_y, size = tf->size_m;
            auto map_path = find_tile_path(gx, gy);
            if (cfg.workspace) map_path = map::workspace_tile_map_for_read(&*cfg.workspace, map_path);
            if (map_path.empty()) continue;
            bool changed = false;
            std::optional<EditorSnapshot::LayerFile> was;
            for (const auto& q : dabs) {
                const float x = q[0] - x0, y = q[1] - y0;
                if (x < -p.radius || y < -p.radius || x > size + p.radius || y > size + p.radius) continue;
                if (!was) was = layer_file_now(gx, gy, map_path, editor::ground_layer_mask_path(map_path, p.layer));
                changed = editor::paint_omsi_ground_layer_mask(map_path, p.layer, size, x, y, p.radius, p.erase, editor::kGroundMaskDefaultPx, 0.5f, 1.f, false) || changed;
            }
            if (!changed) continue;
            if (!std::exchange(pushed, true)) push_undo("terrain_layer");
            keep_layer_file(std::move(*was));
            if (const auto paint = editor::bake_ground_layer_paint_bmp(map_path, cfg.global.ground_textures, cfg.omsi_root, size, 512); !paint.empty()) renderer.invalidate_texture_path(paint);
            reload_terrain_gpu_tile(gx, gy);
        }
        return pushed;
    };
    std::function<void(const AssistantState::Ride&)> as_ride; // (mod_assistant_mcp)
    auto as_apply = [&]() -> bool { // false: not now (the note says why)
        using omsi::ui::i18n::tr_lit;
        if (as_.placing || !as_has_plan() || (view_only && !as_.ride && !as_.extra)) return false;
        if (edit_mode != EditMode::None || group_settle_busy() || row_obj.placing) return as_.note = tr_lit("Primero terminá lo que estás moviendo."), false;
        if (sa_pause_lists) return as_.note = tr_lit("El mapa todavía se está cargando. Probá de nuevo en un momento."), false;
        if (!as_.ride && (as_.undo_was != as_undo_now() || !as_still_there())) { // (the plan names what was there then)
            as_forget();
            return as_.note = tr_lit("El mapa cambió desde que lo preparé. Pedilo de nuevo."), false;
        }
        as_.made.clear(), as_.made_streets.clear();
        if (std::exchange(as_.foreign, false)) as_.decided = 1;
        if (as_.extra) {
            const auto go = std::exchange(as_.extra, nullptr);
            const auto said = go(); // (it may leave something to put)
            if (as_.put.empty()) {
                as_forget();
                as_.note = said;
                return true;
            }
        }
        if (as_.save) {
            as_forget();
            as_.note.clear();
            if (!begin_save_job()) as_.note = panel.status_message(); // (nothing to save, or why not)
            return true;
        }
        if (as_.steps != 0) { // (one a frame: as_tick)
            const int n = as_.steps;
            as_forget();
            as_.note.clear();
            as_.stepping = n;
            return true;
        }
        if (as_.ride) {
            const auto r = *as_.ride;
            as_forget();
            as_.note.clear();
            if (as_ride) as_ride(r);
            return true;
        }
        if (as_.ground || as_.paint) { // (one step of its own)
            const bool done = as_.ground ? as_shape(*as_.ground) : as_paint(*as_.paint);
            as_forget();
            as_.note = done ? tr_lit("Listo (Ctrl+Z lo deshace)") : tr_lit("El suelo ya estaba así: no cambió nada.");
            return true;
        }
        if (as_.draw) { // (one step of its own)
            const auto d = *as_.draw;
            const auto pts = st.pts;
            const int kind = st.draw_kind;
            const bool par = st.draw_par;
            const std::size_t n = edit_splines.size();
            st.only_sli = d.sli;
            st.draw_kind = d.at.size() == 2 ? 0 : 2, st.draw_par = false;
            st.pts.clear();
            for (const auto& p : d.at) st.pts.push_back(st_draw_at(p[0], p[1], sample_terrain_editor_xy(p[0], p[1])));
            st_draw_lay();
            st.pts = pts, st.draw_kind = kind, st.draw_par = par;
            st.only_sli.clear();
            for (std::size_t i = n; i < edit_splines.size(); ++i) as_.made_streets.push_back(edit_splines[i].id);
            as_forget();
            as_.note = as_.made_streets.empty() ? tr_lit("Esos puntos no dan una calle: probá con esquinas más abiertas.") : tr_lit("Listo (Ctrl+Z lo deshace)");
            return true;
        }
        if (as_.ways >= 0) { // (one step of its own)
            const auto spl = group_sel_spl;
            const auto spl_ids = group_sel_spl_ids;
            const int one = selected_spline, scope = st.scope;
            const std::unordered_set<std::int32_t> in(as_.streets.begin(), as_.streets.end());
            group_sel_spl.clear(), selected_spline = -1, st.scope = 0;
            for (std::size_t i = 0; i < edit_splines.size(); ++i)
                if (in.count(edit_splines[i].id)) group_sel_spl.push_back(static_cast<int>(i));
            const auto* first = st_find(as_.streets.front());
            const auto was = first ? first->sli_path : std::filesystem::path{};
            st_ways(as_.ways);
            first = st_find(as_.streets.front());
            as_.note = first && first->sli_path != was ? tr_lit("Listo (Ctrl+Z lo deshace)") : tr_lit("La calle ya estaba así, o no tiene carriles para autos.");
            group_sel_spl = spl, group_sel_spl_ids = spl_ids, selected_spline = one, st.scope = scope;
            as_forget();
            return true;
        }
        if (as_.bump) {
            const int kind = std::exchange(st.bump_kind, 0);
            const std::size_t n = edit_objects.size();
            st_bump(as_.bump_at);
            st.bump_kind = kind;
            as_.note = edit_objects.size() != n ? tr_lit("Listo (Ctrl+Z lo deshace)") : tr_lit("La calle es muy corta para eso.");
            as_forget();
            return true;
        }
        push_undo("assistant");
        if (!as_.gone.empty()) {
            group_sel_obj.clear(), group_sel_obj_ids.clear(), selected_object = -1; // (the streets stay chosen: "this street" goes on being it)
            as_delete(as_.gone);
        }
        if (!as_.streets_gone.empty()) as_delete_streets(as_.streets_gone);
        as_change(as_.moves);
        const std::size_t n = edit_objects.size();
        for (const auto& s : as_.stops) st_stop_at(s.at, s.kind, s.name);
        for (std::size_t i = n; i < edit_objects.size(); ++i) as_.made.push_back(edit_objects[i].id);
        as_.undo_n = undo_stack.size();
        as_.next = 0, as_.placing = true;
        as_.gone.clear(), as_.stops.clear(), as_.lines.clear(), as_.moves.clear(), as_.streets_gone.clear();
        return true;
    };
    auto as_tick = [&]() { // the things, a few ms of them a frame
        if (as_.stepping != 0 && history_step_wanted == 0) {
            const bool back = as_.stepping < 0;
            if (back ? undo_stack.empty() : redo_stack.empty()) as_.stepping = 0;
            else history_step_wanted = back ? -1 : 1, as_.stepping += back ? 1 : -1;
        }
        if (!as_.placing || sa_pause_lists) return; // (while the map loads around, the lists are the worker's)
        using omsi::ui::i18n::tr_lit;
        const auto t0 = std::chrono::steady_clock::now();
        const bool undone = undo_stack.size() < as_.undo_n; // (Ctrl+Z meanwhile: the rest stays away)
        while (!undone && as_.next < as_.put.size() && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() < 5.0) {
            auto o = std::move(as_.put[as_.next++]);
            o.id = next_object_id();
            edit_objects.push_back(o);
            transient_objects.push_back(o);
            spawn_editor_object_gpu(edit_objects.back());
            sync_object_gpu(edit_objects.back());
            persist_editor_xy(o.position.x, o.position.y);
            as_.made.push_back(o.id);
        }
        if (!undone && as_.next < as_.put.size()) return;
        as_.placing = false;
        const std::size_t n = as_.next;
        as_forget();
        st_done();
        as_.note = undone ? "" : tr_lit("Listo (Ctrl+Z lo deshace)");
        if (!undone) panel.set_status(as_.note);
        log::info("assistant: put " + std::to_string(n) + (undone ? ", undone meanwhile" : ""));
    };
    auto as_marks = [&]() { // the plan on the map
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl || as_.placing || sa_pause_lists || !as_has_plan()) return;
        float fw = 1.f, fh = 1.f, sx = 1.f, sy = 1.f, wvp[16]{};
        junc_screen(fw, fh, wvp, sx, sy);
        const ImU32 dark = IM_COL32(20, 17, 15, 255);
        const auto at = [&](float x, float y, float z, ImVec2& q) {
            float a = 0.f, b = 0.f;
            if (!world_to_screen(x, y, z + 0.1f, 0.f, 0.f, fw, fh, wvp, a, b)) return false;
            q = ImVec2(a * sx, b * sy);
            return true;
        };
        ImVec2 q;
        for (const auto& o : as_.put)
            if (at(o.position.x, o.position.y, st_height(o), q)) dl->AddCircleFilled(q, 4.f, IM_COL32(230, 185, 110, 230)), dl->AddCircle(q, 4.f, dark);
        for (const auto& s : as_.stops)
            if (at(s.x, s.y, s.z, q)) dl->AddCircleFilled(q, 7.f, IM_COL32(134, 181, 201, 240)), dl->AddCircle(q, 7.f, dark, 0, 2.f);
        if (as_.bump && at(as_.bump_at.x, as_.bump_at.y, as_.bump_at.z, q)) dl->AddCircleFilled(q, 7.f, IM_COL32(230, 185, 110, 240)), dl->AddCircle(q, 7.f, dark, 0, 2.f);
        if (!as_.gone.empty()) {
            const std::unordered_set<std::int32_t> in(as_.gone.begin(), as_.gone.end());
            for (const auto& o : edit_objects)
                if (in.count(o.id) && at(o.position.x, o.position.y, st_height(o), q)) {
                    dl->AddLine(ImVec2(q.x - 6.f, q.y - 6.f), ImVec2(q.x + 6.f, q.y + 6.f), IM_COL32(217, 115, 107, 255), 3.f);
                    dl->AddLine(ImVec2(q.x - 6.f, q.y + 6.f), ImVec2(q.x + 6.f, q.y - 6.f), IM_COL32(217, 115, 107, 255), 3.f);
                }
        }
        for (const auto& m : as_.moves)
            if (const auto* o = find_edit_obj_mut(m.id)) {
                ImVec2 was;
                const bool from = at(o->position.x, o->position.y, st_height(*o), was), to = at(m.position.x, m.position.y, st_height(m), q);
                if (from && to) dl->AddLine(was, q, IM_COL32(134, 181, 201, 255), 2.f);
                if (to) dl->AddCircleFilled(q, 5.f, IM_COL32(134, 181, 201, 240)), dl->AddCircle(q, 5.f, dark);
            }
        if (as_.draw) {
            ImVec2 was;
            bool on = false;
            for (const auto& p : as_.draw->at) {
                const bool now = at(p[0], p[1], sample_terrain_editor_xy(p[0], p[1]), q);
                if (now && on) dl->AddLine(was, q, IM_COL32(230, 185, 110, 255), 4.f);
                if (now) dl->AddCircleFilled(q, 5.f, IM_COL32(230, 185, 110, 255));
                was = q, on = now;
            }
        }
        if (as_.ground || as_.paint) { // the line, and how far to each side
            const auto& line = as_.ground ? as_.ground->at : as_.paint->at;
            const float r = as_.ground ? as_.ground->radius : as_.paint->radius;
            ImVec2 was;
            bool on = false;
            for (const auto& p : line) {
                const bool now = at(p[0], p[1], sample_terrain_editor_xy(p[0], p[1]), q);
                if (now && on) dl->AddLine(was, q, IM_COL32(230, 185, 110, 255), 3.f);
                was = q, on = now;
                bool ring = false;
                ImVec2 last;
                for (int k = 0; k <= 32; ++k) {
                    const float a = static_cast<float>(k) * 0.19634954f, x = p[0] + r * std::cos(a), y = p[1] + r * std::sin(a);
                    ImVec2 e;
                    const bool seen = at(x, y, sample_terrain_editor_xy(x, y), e);
                    if (seen && ring) dl->AddLine(last, e, IM_COL32(230, 185, 110, 200), 1.5f);
                    last = e, ring = seen;
                }
            }
        }
        if (as_.ride && as_.ride->what == AssistantState::Ride::What::put && at(as_.ride->at[0], as_.ride->at[1], sample_terrain_editor_xy(as_.ride->at[0], as_.ride->at[1]), q))
            dl->AddCircleFilled(q, 8.f, IM_COL32(134, 181, 201, 240)), dl->AddCircle(q, 8.f, dark, 0, 2.f);
        for (const auto* list : {&as_.streets, &as_.streets_gone})
          for (const auto id : *list)
            if (const auto* s = st_find(id)) {
                const ImU32 colour = list == &as_.streets ? IM_COL32(230, 185, 110, 255) : IM_COL32(217, 115, 107, 255);
                ImVec2 was;
                bool on = false;
                for (int i = 0; i <= 12; ++i) {
                    const auto e = spline::evaluate_spline(*s, s->length * static_cast<float>(i) / 12.f);
                    const bool now = at(e.x, e.y, e.z, q);
                    if (now && on) dl->AddLine(was, q, colour, 4.f);
                    was = q, on = now;
                }
            }
    };
