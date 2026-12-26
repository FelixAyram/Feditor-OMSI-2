    // ---------------------------------------------------------------------------------------------------------------
    // Herramientas > Flechas de ruta: the game's own route arrows (Sceneryobjects\Generic\routearrow_*.sco) of the map's
    // lines. Seen or hidden here (the map stays as it is); put for a route of the timetable, whoever made the map, by the
    // generator's rules (routegen/route_arrows.hpp); one by hand; those of a line taken away. Each is one undo step and
    // waits for "Guardar" like any other change; an arrow the map had is never changed when others are put.
    // Only what is loaded gets its arrows: a long route goes on from its button. The map is gone through a slice a picture
    // (2 ms), the working out is a worker's.
    // ---------------------------------------------------------------------------------------------------------------
    namespace arw = omsi::routegen::arrows;
    struct RouteArrows {
        bool open = false;
        // the timetable's routes: each way of each line once
        std::shared_ptr<const std::vector<arw::Route>> routes;
        std::vector<std::string> lines;
        std::uint64_t routes_gen = 0, reading_gen = 0; // (TimeTableMan::generation they were read at)
        std::vector<arw::Route> reading;
        std::size_t read_i = 0;
        std::unordered_map<std::uint64_t, std::size_t> links; // (stop, next stop) -> its StnLink
        std::unordered_set<std::int32_t> with_trip;           // tracks some trip drives
        std::unordered_set<std::uint64_t> seen;
        // what is picked: a line or all of them, all its routes or one
        std::string line;
        bool all = false;
        int route = -1;
        bool down = true;     // "straight on" too
        bool map_own = false; // taking away: those the map had as well
        // the job
        enum Step { idle, scan, working, put, look, take };
        int step = idle;
        bool taking = false, pushed = false;
        const char* why = "route_arrows"; // its undo step
        std::size_t i = 0, n_spl = 0, n_obj = 0, n_before = 0; // (n_before: arrows there before this job)
        struct Old { // an arrow that is on the map
            std::int32_t id = 0;
            int kind = -1;
            double x = 0, y = 0, yaw = 0;
            std::string text;
        };
        std::vector<Old> olds;
        struct Work { // the worker's until done
            std::atomic<bool> done{false};
            std::vector<map::SplineInst> streets;
            std::vector<arw::Lane> lanes;
            std::shared_ptr<const std::vector<arw::Route>> routes;
            std::vector<char> pick;                      // of the routes
            bool many = false;                           // the map has several lines: the signs name theirs
            std::unordered_set<std::int32_t> tiles;      // loaded (index in the map's list), or been to
            std::unordered_set<std::int32_t> been;       // streets and crossings of these routes that were loaded once
            std::vector<arw::Spot> spots;
            bool have[arw::kKinds]{};
            double part_left = 0;                        // of the picked routes, not loaded so far
            std::int32_t next_tile = -1;                 // where that begins
        };
        std::shared_ptr<Work> job;
        std::unordered_set<std::int32_t> gone;           // objects being taken away
        int n_put = 0, n_there = 0, n_more = 0, n_out = 0, n_file = 0, n_gone = 0;
        std::string said;
        // the arrows put in this session: what they say, so that one more line can be added to them
        struct Mine {
            std::vector<arw::Says> says;
            std::vector<std::string> wrote;
        };
        std::unordered_map<std::int32_t, Mine> mine;
        // going on along a route that is not all loaded
        std::string been_of;                             // the pick `been` belongs to
        std::unordered_set<std::int32_t> been, been_tiles;
        double go_t = 0.0;                               // when the camera was sent on
        int go_gx = 0, go_gy = 0;
        // seen or hidden
        bool hidden = false;
        std::size_t hide_n = 0, hide_i = 0;
        std::unordered_map<std::int32_t, bool> is_arrow; // object -> is it one
        // one by hand
        int kind = arw::kLeft;
        char text[256] = "";
        bool pick = false, flip = false, lmb_was = false;
        std::int32_t moving = 0;                         // the one a click puts elsewhere (0: a new one)
        std::int32_t edit_id = 0;                        // the picked one's text being written
        char edit[256] = "";
        bool edit_dirty = false, turning = false;
    } rar;
    // which of the four a .sco is (-1 none): its name, the orange "_dyn" ones too
    auto rar_kind = [](const std::filesystem::path& p) -> int {
        std::wstring n = p.filename().native();
        for (auto& c : n) c = static_cast<wchar_t>(std::towlower(c));
        const auto at = n.find(L"routearrow");
        if (at == std::wstring::npos) return -1;
        const std::wstring rest = n.substr(at + 10);
        if (rest.rfind(L"_l", 0) == 0) return arw::kLeft;
        if (rest.rfind(L"_r", 0) == 0) return arw::kRight;
        if (rest.rfind(L"_dn", 0) == 0) return arw::kDown;
        return rest.find(L"deadend") != std::wstring::npos ? static_cast<int>(arw::kEnd) : -1;
    };
    auto rar_dir = [&]() {
        return (cfg.omsi_root.empty() ? cfg.global.root.parent_path().parent_path() : cfg.omsi_root) / "Sceneryobjects" / "Generic";
    };
    auto rar_yaw = [](double a) { return static_cast<float>(std::fmod(std::fmod(a, 360.0) + 360.0, 360.0)); };
    auto rar_apart = [](double a, double b) { return std::fabs(std::remainder(a - b, 360.0)); };
    auto rar_set_hidden = [&](bool hidden) {
        rar.hidden = hidden;
        rar.hide_n = 0;
        if (hidden) return;
        for (const auto& sp : scene_places) // (but not what the user hid one by one)
            if (const auto it = rar.is_arrow.find(sp.object_id); sp.alive && it != rar.is_arrow.end() && it->second && !panel.imgui_state().hidden_object_ids.count(sp.object_id))
                renderer.set_chunk_visible(sp.chunk, true);
        rar.is_arrow.clear();
    };
    // ---- the routes ----
    // A trip has its track, or only its stops: then the way is the StnLinks' from one to the next. True once they are as the
    // timetable has them now.
    auto rar_read = [&](const auto& over) -> bool {
        const auto& tm = omsi::tt::global_tt_man();
        if (!tm.loaded) return false;
        if (rar.routes && rar.routes_gen == tm.generation) return true;
        const auto& d = tm.data;
        if (rar.reading_gen != tm.generation) {
            rar.reading_gen = tm.generation;
            rar.reading.clear();
            rar.read_i = 0;
            rar.links.clear();
            rar.with_trip.clear();
            rar.seen.clear();
            for (std::size_t i = 0; i < d.stn_links.size(); ++i) rar.links.try_emplace(arw::lane_key(d.stn_links[i].from_id, d.stn_links[i].to_id), i);
        }
        for (; rar.read_i < d.trips.size() + d.tracks.size(); ++rar.read_i) {
            if (over()) return false;
            arw::Route r;
            const auto add = [&](std::int32_t id, std::int32_t path, float len, std::int32_t tile) {
                if (!r.way.empty() && r.way.back().first == id && r.way.back().second == path) return; // (where two links meet)
                r.way.emplace_back(id, path);
                r.len.push_back(len);
                r.tile.push_back(tile);
            };
            if (rar.read_i < d.trips.size()) {
                const auto& t = d.trips[rar.read_i];
                r.line = t.line, r.to = t.terminus, r.name = t.name;
                const int tk = t.track_index == omsi::tt::Trip::kUnresolved ? tm.find_track_by_name(t.track_name) : t.track_index;
                if (tk >= 0 && static_cast<std::size_t>(tk) < d.tracks.size()) {
                    rar.with_trip.insert(tk);
                    for (const auto& e : d.tracks[static_cast<std::size_t>(tk)].entries) add(e.id, e.path_index, e.length, e.tile_index);
                } else {
                    for (std::size_t k = 0; k + 1 < t.stations.size(); ++k)
                        if (const auto it = rar.links.find(arw::lane_key(t.stations[k].object_id, t.stations[k + 1].object_id)); it != rar.links.end())
                            for (const auto& e : d.stn_links[it->second].entries) add(e.id, e.path_index, e.length, e.tile_index);
                }
            } else { // (one drawn here that has no trip yet)
                const std::size_t k = rar.read_i - d.trips.size();
                if (rar.with_trip.count(static_cast<std::int32_t>(k))) continue;
                r.name = d.tracks[k].name;
                for (const auto& e : d.tracks[k].entries) add(e.id, e.path_index, e.length, e.tile_index);
            }
            if (r.way.empty()) continue;
            std::uint64_t h = std::hash<std::string>{}(r.line + "\n" + r.to); // (the same way again, at other hours: once)
            for (const auto& w : r.way) h = (h ^ arw::lane_key(w.first, w.second)) * 1099511628211ull;
            if (rar.seen.insert(h).second) rar.reading.push_back(std::move(r));
        }
        rar.lines.clear();
        for (const auto& r : rar.reading)
            if (std::find(rar.lines.begin(), rar.lines.end(), r.line) == rar.lines.end()) rar.lines.push_back(r.line);
        std::sort(rar.lines.begin(), rar.lines.end(), [](const std::string& a, const std::string& b) { // (9 before 84 before N3)
            const int x = std::atoi(a.c_str()), y = std::atoi(b.c_str());
            if ((x != 0) != (y != 0)) return x != 0;
            return x != y ? x < y : a < b;
        });
        rar.routes = std::make_shared<const std::vector<arw::Route>>(std::move(rar.reading));
        rar.reading = {};
        rar.routes_gen = rar.reading_gen;
        if (!rar.all && std::find(rar.lines.begin(), rar.lines.end(), rar.line) == rar.lines.end()) {
            const auto it = std::find_if(rar.lines.begin(), rar.lines.end(), [](const std::string& l) { return !l.empty(); });
            rar.line = it != rar.lines.end() ? *it : std::string();
        }
        if (rar.route >= static_cast<int>(rar.routes->size()) || (rar.route >= 0 && (*rar.routes)[static_cast<std::size_t>(rar.route)].line != rar.line)) rar.route = -1;
        return true;
    };
    auto rar_picked = [&](std::size_t r) { return rar.all || ((*rar.routes)[r].line == rar.line && (rar.route < 0 || rar.route == static_cast<int>(r))); };
    // ---- the map ----
    // a street's car lanes (on the worker: its .sli may have to be read again)
    const auto rar_street = [](const map::SplineInst& s, std::vector<arw::Lane>& out) {
        const auto def = spline::load_sli_shared(s.sli_path);
        if (!def || s.length < 0.1f || std::none_of(def->paths.begin(), def->paths.end(), [](const auto& p) { return p.typ == 0; })) return;
        float lo = 1e9f, hi = -1e9f;
        for (const auto& pr : def->profiles)
            for (const auto& pt : pr) lo = (std::min)(lo, static_cast<float>(pt.x)), hi = (std::max)(hi, static_cast<float>(pt.x));
        if (lo > hi)
            for (const auto& p : def->paths) lo = (std::min)(lo, static_cast<float>(p.lateral - 0.5f * p.width)), hi = (std::max)(hi, static_cast<float>(p.lateral + 0.5f * p.width));
        const float l = s.mirror ? hi : -lo, r = s.mirror ? -lo : hi;
        const auto m0 = spline::evaluate_spline(s, 0.f), m1 = spline::evaluate_spline(s, s.length);
        for (std::size_t i = 0; i < def->paths.size(); ++i) {
            const auto& p = def->paths[i];
            if (p.typ != 0) continue;
            const auto a = spline::evaluate_spline(s, 0.f, p.lateral, p.height), b = spline::evaluate_spline(s, s.length, p.lateral, p.height);
            arw::Lane n;
            n.id = s.id, n.path = static_cast<int>(i), n.way = p.direction;
            n.ax = a.x, n.ay = a.y, n.az = a.z, n.adx = std::sin(a.heading_rad), n.ady = std::cos(a.heading_rad);
            n.bx = b.x, n.by = b.y, n.bz = b.z, n.bdx = std::sin(b.heading_rad), n.bdy = std::cos(b.heading_rad);
            n.len = s.length;
            n.mx0 = m0.x, n.my0 = m0.y, n.mx1 = m1.x, n.my1 = m1.y;
            n.left = l, n.right = r;
            out.push_back(n);
        }
    };
    // a crossing's lanes, or an arrow that is there (the ground's height is only at hand here)
    auto rar_object = [&](const map::MapObjectInst& o) {
        const auto* sc = sco::peek_sco(o.sco_path);
        if (!sc) return;
        if (sc->special == sco::ScoSpecial::HelpArrow) {
            if (const int k = rar_kind(o.sco_path); k >= 0 && !spline_attach_spawn_ids.count(o.id))
                rar.olds.push_back({o.id, k, o.position.x, o.position.y, o.rotation_deg.x, o.strings.empty() ? std::string() : o.strings[0]});
            return;
        }
        if (std::none_of(sc->paths.begin(), sc->paths.end(), [](const auto& p) { return p.type == 0; })) return;
        const float th = terrain_add(sco::skip_terrain_add(*sc), o.position.x, o.position.y, o.position.z, sco_ground_layer(o, *sc));
        const XMMATRIX world_m = sco_world_matrix(o, nullptr, th, 0.f, 0.f);
        for (std::size_t i = 0; i < sc->paths.size(); ++i) {
            const auto& p = sc->paths[i];
            if (p.type != 0) continue;
            map::SplineInst mini = sco::sco_path_to_spline_inst(p);
            float len = std::abs(p.length); // (some have the arc's degrees there)
            if (std::abs(p.radius) > 0.001f && len > 0.001f && len <= 360.f && len / std::abs(p.radius) > 3.2f) len = std::abs(p.radius) * len * (3.14159265f / 180.f);
            mini.length = (std::max)(0.05f, len);
            const auto at = [&](float t) {
                const auto q = spline::evaluate_spline(mini, t);
                XMFLOAT3 w{};
                XMStoreFloat3(&w, xform_point(world_m, q.x, q.y, q.z));
                return w;
            };
            const float e = (std::min)(0.5f, mini.length * 0.25f);
            const XMFLOAT3 a = at(0.f), a1 = at(e), b1 = at(mini.length - e), b = at(mini.length);
            const double la = std::hypot(a1.x - a.x, a1.y - a.y), lb = std::hypot(b.x - b1.x, b.y - b1.y);
            if (la < 1e-4 || lb < 1e-4) continue;
            arw::Lane n;
            n.id = o.id, n.path = static_cast<int>(i), n.object = true, n.way = p.direction;
            n.ax = a.x, n.ay = a.y, n.az = a.z, n.adx = (a1.x - a.x) / la, n.ady = (a1.y - a.y) / la;
            n.bx = b.x, n.by = b.y, n.bz = b.z, n.bdx = (b.x - b1.x) / lb, n.bdy = (b.y - b1.y) / lb;
            n.len = mini.length;
            rar.job->lanes.push_back(n);
        }
    };
    auto rar_loaded_at = [&](double x, double y) {
        for (const auto& t : world.tiles()) {
            const auto [rx, ry] = tile_rel(t.grid_x, t.grid_y);
            const float m = tile_size_at(t.grid_x, t.grid_y);
            if (x >= rx && y >= ry && x < rx + m && y < ry + m) return true;
        }
        return false;
    };
    // ---- the objects ----
    auto rar_find = [&](std::int32_t id) -> map::MapObjectInst* {
        for (auto& o : edit_objects)
            if (o.id == id) return &o;
        return nullptr;
    };
    // the panel shows the picked object: its old numbers would come back with the next edit there
    auto rar_show = [&](std::int32_t id) {
        if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size() && edit_objects[static_cast<std::size_t>(selected_object)].id == id)
            show_object_at(static_cast<std::size_t>(selected_object));
    };
    auto rar_write = [&](std::int32_t id, const std::string& text) {
        auto* o = rar_find(id);
        if (!o) return;
        if (o->strings.empty()) o->strings.emplace_back();
        o->strings[0] = text; // (the sign is painted again by itself)
        o->string_line_count = (std::max)(o->string_line_count, 1);
        upsert_transient_object(*o);
        persist_editor_xy(o->position.x, o->position.y);
        rar_show(id);
    };
    auto rar_undo = [&](const char* why) {
        if (rar.pushed) return;
        rar.why = why;
        push_undo(why);
        rar.pushed = true;
    };
    auto rar_start = [&](bool taking) {
        if (rar.step != RouteArrows::idle || view_only || !rar.routes || rar.routes->empty()) return;
        rar.step = RouteArrows::scan;
        rar.taking = taking;
        rar.pushed = false;
        rar.i = 0;
        rar.said.clear();
        rar.n_put = rar.n_there = rar.n_more = rar.n_out = rar.n_file = rar.n_gone = 0;
        const std::string of = rar.all ? std::string("*") : rar.line + "\n" + std::to_string(rar.route);
        if (of != rar.been_of) rar.been_of = of, rar.been.clear(), rar.been_tiles.clear();
        if (!taking && rar.hidden) rar_set_hidden(false); // (put to be seen)
    };
    auto rar_finish = [&](bool stopped) {
        namespace i18n = omsi::ui::i18n;
        rar.step = RouteArrows::idle;
        const auto add = [&](const char* fmt, int n) {
            if (n <= 0) return;
            char b[256];
            std::snprintf(b, sizeof b, fmt, n);
            rar.said += (rar.said.empty() ? "" : "\n") + std::string(b);
        };
        if (rar.taking) {
            add(i18n::tr_lit("Flechas quitadas: %d"), rar.n_gone);
            add(i18n::tr_lit("Siguen para otras líneas: %d"), rar.n_more);
            if (rar.said.empty()) rar.said = i18n::tr_lit("No hay flechas de esa línea en lo que está cargado");
        } else {
            add(i18n::tr_lit("Flechas puestas: %d"), rar.n_put);
            add(i18n::tr_lit("Suman esta línea a su texto: %d"), rar.n_more);
            add(i18n::tr_lit("Ya estaban: %d"), rar.n_there);
            add(i18n::tr_lit("Caen fuera de lo cargado: %d"), rar.n_out);
            add(i18n::tr_lit("Sin poner porque falta su .sco en Sceneryobjects\\Generic: %d"), rar.n_file);
            if (rar.said.empty()) rar.said = i18n::tr_lit("Ningún giro de ese recorrido en lo que está cargado");
        }
        if (stopped) rar.said = std::string(i18n::tr_lit("Se detuvo: el mapa cambió mientras tanto")) + "\n" + rar.said;
        if (rar.pushed) refresh_editor_lists();
        panel.set_status(rar.said.substr(0, rar.said.find('\n')));
        log::info("route arrows " + std::string(rar.taking ? "taken" : "put") + ": " + std::to_string(rar.taking ? rar.n_gone : rar.n_put) + ", there " +
                  std::to_string(rar.n_there) + ", texts " + std::to_string(rar.n_more) + ", outside " + std::to_string(rar.n_out) +
                  (rar.job ? ", spots " + std::to_string(rar.job->spots.size()) + ", lanes " + std::to_string(rar.job->lanes.size()) : std::string()));
    };
    // does a sign speak of this line? (its number as a word of its own)
    auto rar_names = [](const std::string& text, const std::string& ref) {
        if (ref.empty()) return false;
        if (ref.find(' ') != std::string::npos) return text.find(ref) != std::string::npos;
        std::size_t at = 0;
        while (at < text.size()) {
            const std::size_t end = (std::min)(text.find_first_of(" @/,;", at), text.size());
            if (end - at == ref.size() && text.compare(at, end - at, ref) == 0) return true;
            at = end + 1;
        }
        return false;
    };
    // ---- putting them ----
    auto rar_put_step = [&](const auto& over) {
        const auto job = rar.job;
        for (; rar.i < job->spots.size(); ++rar.i) {
            if (over()) return;
            const auto& s = job->spots[rar.i];
            std::vector<arw::Says> says;
            bool mine_too = false;
            for (const int r : s.routes) {
                if (!job->pick[static_cast<std::size_t>(r)]) continue;
                mine_too = true;
                const auto& q = (*job->routes)[static_cast<std::size_t>(r)];
                if (std::none_of(says.begin(), says.end(), [&](const auto& o) { return o.ref == q.line && o.to == q.to; })) says.push_back({q.line, q.to});
            }
            if (!mine_too || (s.kind == arw::kDown && !rar.down)) continue;
            if (!job->have[s.kind]) {
                ++rar.n_file;
                continue;
            }
            // One that is there: ours says this line too from now on; one of the map's stays as it is, and is enough where it
            // tells the same (with one line on the map: whatever it says).
            RouteArrows::Old* ours = nullptr;
            bool there = false;
            for (std::size_t k = 0; k < rar.olds.size(); ++k) {
                auto& o = rar.olds[k];
                if (o.kind != s.kind || rar_apart(o.yaw, s.yaw) > 30) continue;
                const double d = std::hypot(o.x - s.x, o.y - s.y);
                if (d > 15) continue;
                if (d < 2.5 && rar.mine.count(o.id)) {
                    ours = &o;
                    break;
                }
                if (k >= rar.n_before) continue; // (the one beside it, just put)
                there |= s.kind == arw::kEnd || !job->many || std::all_of(says.begin(), says.end(), [&](const auto& q) { return q.ref.empty() || rar_names(o.text, q.ref); });
            }
            if (ours) {
                auto& m = rar.mine[ours->id];
                for (const auto& q : says)
                    if (std::none_of(m.says.begin(), m.says.end(), [&](const auto& o) { return o.ref == q.ref && o.to == q.to; })) m.says.push_back(q);
                const std::string text = s.kind == arw::kEnd ? std::string() : arw::text_of(m.says, job->many);
                // (not one whose text was changed by hand since)
                if (text != ours->text && std::find(m.wrote.begin(), m.wrote.end(), ours->text) != m.wrote.end()) {
                    rar_undo("route_arrows");
                    rar_write(ours->id, text);
                    ours->text = text;
                    m.wrote.push_back(text);
                    ++rar.n_more;
                } else {
                    ++rar.n_there;
                }
                continue;
            }
            if (there) {
                ++rar.n_there;
                continue;
            }
            // (one for another line hangs there: beside it)
            double x = s.x, y = s.y;
            const double rad = s.yaw / 57.29577951308232, step = s.kind == arw::kLeft ? -arw::kNext : arw::kNext;
            for (int n = 0; n < 3; ++n) {
                if (std::none_of(rar.olds.begin(), rar.olds.end(), [&](const auto& o) { return rar_apart(o.yaw, s.yaw) <= 30 && std::hypot(o.x - x, o.y - y) < 3; })) break;
                x += std::cos(rad) * step, y -= std::sin(rad) * step;
            }
            if (!rar_loaded_at(x, y)) {
                ++rar.n_out;
                continue;
            }
            rar_undo("route_arrows");
            // (from the ground there, as the game's maps have them; over a bridge or in a cutting from the road)
            const float px = static_cast<float>(x), py = static_cast<float>(y), g = sample_terrain_editor_xy(px, py), road = static_cast<float>(s.z);
            const std::string text = s.kind == arw::kEnd ? std::string() : arw::text_of(says, job->many);
            const std::int32_t id = st_put(rar_dir() / arw::kFile[s.kind], px, py, std::fabs(g - road) < 3.f ? g : road, rar_yaw(s.yaw), 0, {text});
            if (id == 0) {
                ++rar.n_file;
                continue;
            }
            rar.mine[id] = {says, {text}};
            rar.olds.push_back({id, s.kind, x, y, s.yaw, text});
            ++rar.n_put;
        }
        // (what was loaded of it is done: going on looks for the rest)
        rar.been = job->been;
        rar_finish(false);
    };
    // ---- taking them away ----
    // Those of the picked line: the ones put here, or that hang right where the rules put them; with "map_own" also whatever
    // names the line. One that speaks of other lines too stays and loses this one.
    auto rar_look_step = [&](const auto& over) {
        const auto job = rar.job;
        const auto& routes = *job->routes;
        for (; rar.i < rar.olds.size(); ++rar.i) {
            if (over()) return;
            auto& o = rar.olds[rar.i]; // (the "not this way" ones come last)
            const arw::Spot* spot = nullptr;
            for (const auto& s : job->spots)
                if (s.kind == o.kind && rar_apart(s.yaw, o.yaw) < 5 && std::hypot(s.x - o.x, s.y - o.y) < 1.5) spot = &s;
            const auto m = rar.mine.find(o.id);
            const bool ours = spot || m != rar.mine.end();
            if (!ours && !rar.map_own) continue;
            // whose it is
            std::vector<arw::Says> others, own;
            const auto sort_out = [&](const std::string& ref, const std::string& to, bool picked) {
                auto& v = picked ? own : others;
                if (std::none_of(v.begin(), v.end(), [&](const auto& q) { return q.ref == ref && q.to == to; })) v.push_back({ref, to});
            };
            if (m != rar.mine.end())
                for (const auto& q : m->second.says) {
                    bool picked = false;
                    for (std::size_t r = 0; r < routes.size() && !picked; ++r) picked = job->pick[r] && routes[r].line == q.ref && routes[r].to == q.to;
                    sort_out(q.ref, q.to, picked);
                }
            else if (spot)
                for (const int r : spot->routes) sort_out(routes[static_cast<std::size_t>(r)].line, routes[static_cast<std::size_t>(r)].to, job->pick[static_cast<std::size_t>(r)] != 0);
            if (o.kind == arw::kEnd) { // (it names nobody: it goes with the last arrow of its crossing)
                const auto by = [&](bool going) {
                    return std::any_of(rar.olds.begin(), rar.olds.end(), [&](const auto& q) {
                        return (q.kind == arw::kLeft || q.kind == arw::kRight) && (rar.gone.count(q.id) != 0) == going && std::hypot(q.x - o.x, q.y - o.y) < 45;
                    });
                };
                if (!by(false) && (own.empty() ? rar.map_own && by(true) : true)) rar.gone.insert(o.id);
                continue;
            }
            std::string left; // what it says without the picked line ("": nothing to say any more)
            if (ours) {
                if (own.empty()) continue;
                if (m == rar.mine.end()) { // (put in another session: whom it speaks of is in its text)
                    if (job->many && std::none_of(own.begin(), own.end(), [&](const auto& q) { return rar_names(o.text, q.ref); })) continue;
                    if (job->many) others.erase(std::remove_if(others.begin(), others.end(), [&](const auto& q) { return !rar_names(o.text, q.ref); }), others.end());
                    else others.erase(std::remove_if(others.begin(), others.end(), [&](const auto& q) { return o.text.find(arw::text_of({q}, false)) == std::string::npos; }), others.end());
                }
                if (!others.empty()) left = arw::text_of(others, job->many);
            } else {
                bool names = !job->many; // (one line on the map: they are all its)
                for (std::size_t r = 0; r < routes.size() && !names; ++r) names = job->pick[r] && rar_names(o.text, routes[r].line);
                if (!names) continue;
                bool more = false;
                for (const auto& l : rar.lines) {
                    bool picked = false;
                    for (std::size_t r = 0; r < routes.size() && !picked; ++r) picked = job->pick[r] && routes[r].line == l;
                    more |= !picked && rar_names(o.text, l);
                }
                if (more) { // the same rows without its number
                    std::istringstream rows(o.text);
                    for (std::string row; std::getline(rows, row, '@');) {
                        std::istringstream words(row);
                        std::string kept;
                        for (std::string w; words >> w;) {
                            bool drop = false;
                            for (std::size_t r = 0; r < routes.size() && !drop; ++r) drop = job->pick[r] && !routes[r].line.empty() && (w == routes[r].line || w == routes[r].line + "/" || w == routes[r].line + ",");
                            if (!drop) kept += (kept.empty() ? "" : " ") + w;
                        }
                        if (!kept.empty()) left += (left.empty() ? "" : "@") + kept;
                    }
                }
            }
            if (left.empty()) {
                rar.gone.insert(o.id);
                continue;
            }
            if (left == o.text) continue;
            rar_undo("route_arrows_del");
            rar_write(o.id, left);
            o.text = left;
            if (m != rar.mine.end()) m->second.says = others, m->second.wrote.push_back(left);
            ++rar.n_more;
        }
        if (rar.gone.empty()) return rar_finish(false);
        rar_undo("route_arrows_del");
        rar.step = RouteArrows::take;
        rar.i = 0;
        rar.n_obj = scene_places.size();
    };
    auto rar_take_step = [&](const auto& over) {
        if (scene_places.size() < rar.n_obj) rar.i = 0; // (put together anew meanwhile)
        rar.n_obj = scene_places.size();
        for (; rar.i < scene_places.size(); ++rar.i) {
            if ((rar.i & 255u) == 255u && over()) return;
            auto& sp = scene_places[rar.i];
            if (!sp.alive || !rar.gone.count(sp.object_id)) continue;
            sp.alive = false;
            sp.pinned = false;
            renderer.set_chunk_visible(sp.chunk, false);
        }
        for (const auto id : rar.gone) {
            mark_editor_object_deleted(id);
            rar.mine.erase(id);
        }
        for (const auto& o : edit_objects)
            if (rar.gone.count(o.id)) persist_editor_xy(o.position.x, o.position.y), ++rar.n_gone;
        const auto going = [&](const map::MapObjectInst& o) { return rar.gone.count(o.id) != 0; };
        edit_objects.erase(std::remove_if(edit_objects.begin(), edit_objects.end(), going), edit_objects.end());
        transient_objects.erase(std::remove_if(transient_objects.begin(), transient_objects.end(), going), transient_objects.end());
        edit_obj_index_size = static_cast<std::size_t>(-1); // (places in the list are others now)
        selected_object = -1;
        group_sel_obj.clear();
        group_sel_obj_ids.clear();
        panel.clear_selection_props();
        rar.gone.clear();
        rar_finish(false);
    };
    // ---- a slice every picture ----
    auto rar_tick = [&]() {
        const auto t0 = std::chrono::steady_clock::now();
        const auto over = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > 2.0; };
        // hidden ones: what comes in is looked at right away, then all of them round and round (others show objects again)
        if (rar.hidden && !scene_places.empty()) {
            ensure_edit_obj_index();
            const auto hide = [&](ScenePlace& sp) {
                if (!sp.alive) return;
                auto it = rar.is_arrow.find(sp.object_id);
                if (it == rar.is_arrow.end()) {
                    const auto o = edit_obj_by_id.find(sp.object_id);
                    if (o == edit_obj_by_id.end() || !o->second) return;
                    const auto* sc = sco::peek_sco(o->second->sco_path);
                    if (!sc) return;
                    it = rar.is_arrow.emplace(sp.object_id, sc->special == sco::ScoSpecial::HelpArrow).first;
                }
                if (it->second) renderer.set_chunk_visible(sp.chunk, false);
            };
            if (rar.hide_n > scene_places.size()) rar.hide_n = 0;
            for (int round = 0; round < 1500 && !over();) {
                if (rar.hide_n < scene_places.size()) hide(scene_places[rar.hide_n++]);
                else hide(scene_places[rar.hide_i++ % scene_places.size()]), ++round;
            }
        }
        if (rar.open || rar.step != RouteArrows::idle || rar.go_t > 0.0) (void)rar_read(over);
        // sent on along the route: once its tiles are in, the arrows there
        if (rar.go_t > 0.0 && rar.step == RouteArrows::idle && !stream_busy()) {
            const double waited = glfwGetTime() - rar.go_t;
            if ((waited > 0.7 && world.has_tile(rar.go_gx, rar.go_gy)) || waited > 20.0) {
                rar.go_t = 0.0;
                camera.target_z = camera.ground_z = sample_terrain_editor_xy(camera.target_x, camera.target_y);
                rar_start(false);
            }
        }
        if (rar.step == RouteArrows::idle) return;
        if (stream_busy()) { // (the lists are away with the streaming's worker)
            if (rar.step == RouteArrows::scan) rar.i = 0;
            return;
        }
        if (edit_mode != EditMode::None) return;
        if (rar.pushed && (undo_stack.empty() || undo_stack.back().action != rar.why)) { // (undone, or something else was done)
            if (rar.step == RouteArrows::take) // (some are off the screen already, and stay on the map)
                for (const auto id : rar.gone)
                    if (auto* o = rar_find(id)) spawn_editor_object_gpu(*o);
            rar.gone.clear();
            return rar_finish(true);
        }
        if (rar.step == RouteArrows::scan) {
            if (!rar.routes || rar.routes_gen != omsi::tt::global_tt_man().generation) return; // (being read again)
            if (rar.i == 0 || rar.n_spl != edit_splines.size() || rar.n_obj != edit_objects.size()) { // (from the start when something came or went)
                rar.i = 0;
                rar.n_spl = edit_splines.size(), rar.n_obj = edit_objects.size();
                rar.olds.clear();
                rar.gone.clear();
                rar.job = std::make_shared<RouteArrows::Work>();
                rar.job->streets.reserve(rar.n_spl);
            }
            for (; rar.i < rar.n_spl + rar.n_obj; ++rar.i) {
                if (rar.i > 0 && over()) return;
                if (rar.i < rar.n_spl) rar.job->streets.push_back(edit_splines[rar.i]);
                else rar_object(edit_objects[rar.i - rar.n_spl]);
            }
            auto& job = *rar.job;
            job.routes = rar.routes;
            job.pick.resize(job.routes->size());
            for (std::size_t r = 0; r < job.pick.size(); ++r) job.pick[r] = rar_picked(r) ? 1 : 0;
            job.many = std::count_if(rar.lines.begin(), rar.lines.end(), [](const std::string& l) { return !l.empty(); }) > 1;
            job.been = rar.been;
            job.tiles = rar.been_tiles;
            for (const auto& t : world.tiles())
                if (const auto k = map::get_kachel_index_with_coord(cfg.global, t.grid_x, t.grid_y); k >= 0) job.tiles.insert(static_cast<std::int32_t>(k));
            omsi::JobSystem::global().submit([job = rar.job, dir = rar_dir(), rar_street]() {
                try {
                    for (const auto& s : job->streets) rar_street(s, job->lanes);
                    // (the models too: the first of each would be read from the disk while the picture waits)
                    for (int k = 0; k < arw::kKinds; ++k) {
                        std::error_code ec;
                        job->have[k] = std::filesystem::exists(dir / arw::kFile[k], ec);
                        if (!job->have[k]) continue;
                        if (const auto* sc = sco::load_sco(dir / arw::kFile[k]))
                            for (const auto& m : sc->meshes)
                                if (m.is_o3d) (void)o3d::load_mapped_shared(m.mesh_file);
                    }
                    std::vector<std::vector<char>> got;
                    job->spots = arw::plan(job->lanes, *job->routes, got);
                    // how much of the picked routes was not loaded yet, and where that begins
                    const auto& routes = *job->routes;
                    for (std::size_t r = 0; r < routes.size(); ++r)
                        for (std::size_t i = 0; job->pick[r] && i < got[r].size(); ++i)
                            if (got[r][i]) job->been.insert(routes[r].way[i].first);
                    double all = 0, left = 0;
                    for (std::size_t r = 0; r < routes.size(); ++r)
                        for (std::size_t i = 0; job->pick[r] && i < got[r].size(); ++i) {
                            const double l = (std::max)(1.f, routes[r].len[i]);
                            const std::int32_t t = routes[r].tile[i];
                            all += l;
                            if (job->been.count(routes[r].way[i].first) || job->tiles.count(t)) continue; // (its tile is here and it is not: the map lost it)
                            left += l;
                            if (job->next_tile < 0) job->next_tile = t;
                        }
                    job->part_left = all > 0 ? left / all : 0;
                } catch (...) {
                    job->spots.clear();
                }
                job->done.store(true, std::memory_order_release);
            });
            rar.step = RouteArrows::working;
            return;
        }
        if (rar.step == RouteArrows::working) {
            if (!rar.job->done.load(std::memory_order_acquire)) return;
            std::stable_sort(rar.olds.begin(), rar.olds.end(), [](const auto& a, const auto& b) { return a.kind < b.kind; });
            rar.i = 0;
            rar.n_before = rar.olds.size();
            rar.step = rar.taking ? RouteArrows::look : RouteArrows::put;
            return;
        }
        if (rar.step == RouteArrows::put) rar_put_step(over);
        else if (rar.step == RouteArrows::look) rar_look_step(over);
        else rar_take_step(over);
    };
    // The camera to where the rest of the route begins; its arrows follow once that is loaded.
    auto rar_go_on = [&]() {
        if (!rar.job || rar.step != RouteArrows::idle) return;
        const std::int32_t ti = rar.job->next_tile;
        if (ti < 0 || static_cast<std::size_t>(ti) >= cfg.global.tiles.size()) return;
        const auto& t = cfg.global.tiles[static_cast<std::size_t>(ti)];
        rar.been_tiles.insert(ti); // (whatever is not there then is not on the map)
        const auto [wx, wy] = world_from_tile_local(150.f, 150.f, t.grid_x, t.grid_y);
        map::EntryPoint ep{};
        ep.position.x = wx, ep.position.y = wy, ep.position.z = camera.target_z;
        ep.position_local = ep.position;
        ep.rotation_quat.w = 1.f;
        ep.name = omsi::ui::i18n::tr_lit("Flechas de ruta");
        rar.go_gx = t.grid_x, rar.go_gy = t.grid_y;
        rar.go_t = glfwGetTime();
        teleport_camera_to_entrypoint(ep, "route_arrows");
    };
    // ---- one by hand ----
    // the way traffic goes on the lane under a place, else the way one looks
    auto rar_heading = [&](float x, float y) -> float {
        StreetTools::Spot at;
        const auto* s = st_street_at(x, y, 22.f, at) ? st_find(at.id) : nullptr;
        if (!s) {
            float ex = 0.f, ey = 0.f, ez = 0.f;
            camera.eye_position(ex, ey, ez);
            return rar_yaw(std::atan2(x - ex, y - ey) * 57.2957795);
        }
        const auto e = spline::evaluate_spline(*s, at.along);
        const float off = (x - e.x) * std::cos(e.heading_rad) - (y - e.y) * std::sin(e.heading_rad);
        bool against = off < 0.f;
        float best = 1e9f;
        if (const auto def = spline::load_sli_shared(s->sli_path))
            for (const auto& p : def->paths) {
                const float d = std::fabs((s->mirror ? -p.lateral : p.lateral) - off);
                if (p.typ == 0 && d < best) best = d, against = p.direction == 1 || (p.direction == 2 && off < 0.f);
            }
        return rar_yaw(e.heading_rad * 57.2957795 + (against ? 180.0 : 0.0));
    };
    // rows on the screen, '@' in the file
    auto rar_to_rows = [](const std::string& s, char* out, std::size_t n) {
        std::string t = s;
        std::replace(t.begin(), t.end(), '@', '\n');
        std::snprintf(out, n, "%s", t.c_str());
    };
    auto rar_of_rows = [](const char* s) {
        std::string t = s;
        while (!t.empty() && (t.back() == '\n' || t.back() == ' ')) t.pop_back();
        std::replace(t.begin(), t.end(), '\n', '@');
        return t;
    };
    auto rar_moved = [&](map::MapObjectInst& o) {
        sync_object_gpu(o);
        upsert_transient_object(o);
        persist_editor_xy(o.position.x, o.position.y);
    };
    auto rar_text_done = [&]() { // what was written goes on its sign
        if (!rar.edit_dirty) return;
        rar.edit_dirty = false;
        if (const auto* o = rar_find(rar.edit_id); !o || rar_of_rows(rar.edit) == (o->strings.empty() ? std::string() : o->strings[0])) return;
        push_undo("route_arrow_text");
        rar_write(rar.edit_id, rar_of_rows(rar.edit));
    };
    auto rar_pick_view = [&]() {
        namespace i18n = omsi::ui::i18n;
        const bool lmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        const bool down = lmb && !rar.lmb_was;
        rar.lmb_was = lmb;
        if (!rar.pick) return;
        if (!rar.open || view_only || st.pick != StreetTools::none || edit_mode != EditMode::None || ImGui::IsKeyPressed(ImGuiKey_Escape) || (rar.moving != 0 && !sa_pause_lists && !rar_find(rar.moving))) {
            rar.pick = false;
            return;
        }
        lc.pick = true; // (the click is this tool's: it selects nothing; st_tick lets go of it)
        if (sa_pause_lists) return; // (the objects are out with the streaming's worker: one put now would be lost)
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl || imgui_overlay.wants_capture_mouse() || panel.pointer_over_panel()) return;
        if (ImGui::IsKeyPressed(ImGuiKey_Tab)) rar.flip = !rar.flip;
        float fw = 1.f, fh = 1.f, sx = 1.f, sy = 1.f, wvp[16]{}, mx = 0.f, my = 0.f;
        junc_screen(fw, fh, wvp, sx, sy);
        input::cursor_to_framebuffer(window, mx, my, fw, fh);
        const float keep = camera.ground_z;
        camera.ground_z = camera.target_z;
        const auto hit = camera.hit_ground_xy(mx, my, fw, fh);
        camera.ground_z = keep;
        if (!hit) return;
        const float x = hit->x, y = hit->y, z = sample_terrain_editor_xy(x, y);
        const float yaw = rar_yaw(rar_heading(x, y) + (rar.flip ? 180.0 : 0.0)), h = yaw * 0.0174532925f;
        // its pole on the ground and which way its reader drives
        const auto proj = [&](float wx, float wy, float wz, ImVec2& out) {
            float a = 0.f, b = 0.f;
            if (!world_to_screen(wx, wy, wz, 0.f, 0.f, fw, fh, wvp, a, b)) return false;
            out = ImVec2(a * sx, b * sy);
            return true;
        };
        ImVec2 foot{}, top{}, from{}, to{};
        const ImU32 col = IM_COL32(110, 230, 140, 255);
        if (proj(x, y, z, foot) && proj(x, y, z + 6.f, top)) dl->AddLine(foot, top, col, 2.f), dl->AddCircle(foot, 6.f, col, 0, 2.f);
        if (proj(x - std::sin(h) * 5.f, y - std::cos(h) * 5.f, z + 0.3f, from) && proj(x + std::sin(h) * 5.f, y + std::cos(h) * 5.f, z + 0.3f, to)) {
            dl->AddLine(from, to, col, 3.f);
            junc_arrow_head(dl, from, to, col);
        }
        const ImVec2 m = ImGui::GetMousePos();
        lc_label(dl, ImVec2(m.x, m.y - 24.f), i18n::tr_lit("Clic: poner acá  (Tab: darla vuelta, Esc: dejar)"));
        if (!down) return;
        if (rar.hidden) rar_set_hidden(false);
        if (rar.moving != 0) {
            push_undo("route_arrow_move");
            auto& o = *rar_find(rar.moving);
            persist_editor_xy(o.position.x, o.position.y); // (the tile it leaves)
            o.position.x = x, o.position.y = y, o.position.z = 0.f;
            o.rotation_deg.x = yaw;
            rar_moved(o);
            rar_show(o.id);
            rar.pick = false;
            return;
        }
        const auto file = rar_dir() / arw::kFile[rar.kind];
        if (!sco::load_sco(file)) {
            panel.set_status(i18n::tr_lit("Falta ese .sco en Sceneryobjects\\Generic"));
            return;
        }
        push_undo("route_arrow");
        const std::int32_t id = st_put(file, x, y, z, yaw, 0, {rar.kind == arw::kEnd ? std::string() : rar_of_rows(rar.text)});
        if (id == 0) return pop_undo("route_arrow");
        selected_spline = -1;
        group_sel_obj.clear(), group_sel_obj_ids.clear(), group_sel_spl.clear(), group_sel_spl_ids.clear();
        selected_object = static_cast<int>(edit_objects.size()) - 1;
        show_object_at(static_cast<std::size_t>(selected_object));
        refresh_editor_lists();
        panel.set_status(i18n::tr_lit("Flecha puesta (Ctrl+Z deshace)"));
    };
    auto rar_window = [&]() {
        namespace i18n = omsi::ui::i18n;
        namespace th = omsi::ui::theme;
        ImGui::SetNextWindowSize(ImVec2(370.f, 0.f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin((std::string(i18n::tr_lit("Flechas de ruta")) + "###route_arrows").c_str(), &rar.open, ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        bool seen = !rar.hidden;
        if (ImGui::Checkbox(i18n::tr_lit("Ver las flechas en el editor"), &seen)) rar_set_hidden(!seen);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Sólo cambia lo que se ve acá: el mapa queda igual."));
        // ---- a line's ----
        ImGui::SeparatorText(i18n::tr_lit("Las de un recorrido"));
        const auto& tm = omsi::tt::global_tt_man();
        const bool ready = rar.routes && rar.routes_gen == tm.generation;
        const bool busy = rar.step != RouteArrows::idle || rar.go_t > 0.0;
        if (!ready) ImGui::TextDisabled("%s", i18n::tr_lit("Leyendo los recorridos del mapa..."));
        else if (rar.routes->empty()) ImGui::TextWrapped("%s", i18n::tr_lit("Este mapa no tiene recorridos. Se hacen en Tracks / Trips, o vienen con un mapa generado o importado."));
        else {
            const auto& routes = *rar.routes;
            const auto line_name = [&](const std::string& l) { return l.empty() ? std::string(i18n::tr_lit("(sin número)")) : l; };
            ImGui::BeginDisabled(busy || view_only);
            ImGui::SetNextItemWidth(200.f);
            if (ImGui::BeginCombo(i18n::tr_lit("Línea"), rar.all ? i18n::tr_lit("Todas las líneas") : line_name(rar.line).c_str())) {
                if (ImGui::Selectable(i18n::tr_lit("Todas las líneas"), rar.all)) rar.all = true, rar.route = -1;
                for (const auto& l : rar.lines)
                    if (ImGui::Selectable((line_name(l) + "##line" + l).c_str(), !rar.all && l == rar.line)) rar.all = false, rar.line = l, rar.route = -1;
                ImGui::EndCombo();
            }
            if (!rar.all) {
                const auto route_name = [&](int r) {
                    const auto& q = routes[static_cast<std::size_t>(r)];
                    return q.to.empty() ? q.name : q.to + " (" + q.name + ")";
                };
                ImGui::SetNextItemWidth(200.f);
                if (ImGui::BeginCombo(i18n::tr_lit("Recorrido"), rar.route < 0 ? i18n::tr_lit("Todos los de la línea") : route_name(rar.route).c_str())) {
                    if (ImGui::Selectable(i18n::tr_lit("Todos los de la línea"), rar.route < 0)) rar.route = -1;
                    for (int r = 0; r < static_cast<int>(routes.size()); ++r)
                        if (routes[static_cast<std::size_t>(r)].line == rar.line && ImGui::Selectable((route_name(r) + "##route" + std::to_string(r)).c_str(), r == rar.route)) rar.route = r;
                    ImGui::EndCombo();
                }
            }
            ImGui::Checkbox(i18n::tr_lit("También las de seguir derecho"), &rar.down);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("En los cruces donde ese recorrido sigue derecho y otro dobla."));
            if (ImGui::Button(i18n::tr_lit("Poner flechas"), ImVec2(-FLT_MIN, 30.f))) rar_start(false);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Pasado cada giro, con el destino, como en los mapas de OMSI. Las que ya tiene el mapa quedan como están. "
                                                     "Se deshace con Ctrl+Z y se guarda recién cuando guardás el mapa."));
            if (ImGui::Button(rar.all ? i18n::tr_lit("Quitar las de todas las líneas") : i18n::tr_lit("Quitar las de esta línea"), ImVec2(-FLT_MIN, 0.f))) rar_start(true);
            ImGui::Checkbox(i18n::tr_lit("Al quitar, también las que ya traía el mapa"), &rar.map_own);
            ImGui::EndDisabled();
        }
        if (rar.go_t > 0.0) ImGui::TextDisabled("%s", i18n::tr_lit("Cargando la parte que sigue..."));
        else if (rar.step == RouteArrows::scan || rar.step == RouteArrows::working) ImGui::TextDisabled("%s", i18n::tr_lit("Mirando las calles..."));
        else if (rar.step == RouteArrows::put && rar.job) ImGui::TextDisabled(i18n::tr_lit("Poniendo: %d de %d"), static_cast<int>(rar.i), static_cast<int>(rar.job->spots.size()));
        else if (rar.step != RouteArrows::idle) ImGui::TextDisabled("%s", i18n::tr_lit("Quitando..."));
        else if (!rar.said.empty()) {
            ImGui::TextWrapped("%s", rar.said.c_str());
            if (!rar.taking && rar.job && rar.job->part_left > 0.005) {
                ImGui::TextColored(th::rgb(th::warning), i18n::tr_lit("Falta el %.0f %% del recorrido: no está cargado"), rar.job->part_left * 100.0);
                if (rar.job->next_tile >= 0 && ImGui::Button(i18n::tr_lit("Ir a lo que falta y poner las de ahí"), ImVec2(-FLT_MIN, 0.f))) rar_go_on();
            }
        }
        // ---- one ----
        ImGui::SeparatorText(i18n::tr_lit("Una sola"));
        const char* kinds[] = {i18n::tr_lit("Doblar a la izquierda"), i18n::tr_lit("Doblar a la derecha"), i18n::tr_lit("Seguir derecho"), i18n::tr_lit("Por acá no")};
        std::int32_t sel = 0; // the arrow picked on the map (one that hangs on a spline is changed with that)
        if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size())
            if (const auto& o = edit_objects[static_cast<std::size_t>(selected_object)]; rar_kind(o.sco_path) >= 0 && !spline_attach_spawn_ids.count(o.id)) sel = o.id;
        if (rar.edit_id != sel) { // (another one was picked while its text was being written)
            rar_text_done();
            rar.edit_id = sel;
            rar.turning = false;
            if (rar.moving != 0 && rar.moving != sel) rar.pick = false, rar.moving = 0;
        }
        ImGui::BeginDisabled(view_only || busy || edit_mode != EditMode::None);
        if (sel == 0 || (rar.pick && rar.moving == 0)) { // (putting several: the last one is picked)
            ImGui::SetNextItemWidth(200.f);
            ImGui::Combo(i18n::tr_lit("Flecha"), &rar.kind, kinds, arw::kKinds);
            if (rar.kind != arw::kEnd) {
                ImGui::InputTextMultiline("##rar_text", rar.text, sizeof rar.text, ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 4.6f));
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Lo que dice: hasta 4 renglones de unas 12 letras. Arriba el número de línea, si el mapa tiene varias, y abajo el destino."));
            }
            const bool on = rar.pick && rar.moving == 0;
            if (ImGui::Button(on ? i18n::tr_lit("Dejar de poner (Esc)") : i18n::tr_lit("Ponerla con un clic en el mapa"), ImVec2(-FLT_MIN, 0.f))) {
                rar.pick = !on, rar.moving = 0, rar.flip = false;
                if (rar.pick) lc.click = false, st.pick = StreetTools::none; // (one tool takes the click)
            }
            ImGui::TextDisabled("%s", i18n::tr_lit("O elegí una flecha del mapa para cambiarla."));
        } else {
            auto* o = rar_find(sel);
            int kind = rar_kind(o->sco_path);
            ImGui::SetNextItemWidth(200.f);
            if (ImGui::Combo(i18n::tr_lit("Flecha"), &kind, kinds, arw::kKinds)) {
                if (const auto file = rar_dir() / arw::kFile[kind]; sco::load_sco(file)) {
                    push_undo("route_arrow_kind");
                    o->sco_path = file;
                    fill_sco_map_extras(*o);
                    upsert_transient_object(*o);
                    spawn_editor_object_gpu(*o);
                    persist_editor_xy(o->position.x, o->position.y);
                    rar_show(sel);
                    refresh_editor_lists();
                } else {
                    panel.set_status(i18n::tr_lit("Falta ese .sco en Sceneryobjects\\Generic"));
                }
            }
            if (!rar.edit_dirty) rar_to_rows(o->strings.empty() ? std::string() : o->strings[0], rar.edit, sizeof rar.edit);
            ImGui::PushID(sel);
            if (ImGui::InputTextMultiline("##rar_edit", rar.edit, sizeof rar.edit, ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 4.6f))) rar.edit_dirty = true;
            if (ImGui::IsItemDeactivated()) rar_text_done();
            ImGui::PopID();
            float yaw = o->rotation_deg.x;
            ImGui::SetNextItemWidth(130.f);
            const bool turned = ImGui::DragFloat(i18n::tr_lit("Rumbo"), &yaw, 1.f, 0.f, 0.f, "%.0f°");
            const bool turn_end = ImGui::IsItemDeactivated();
            ImGui::SameLine();
            const bool about = ImGui::Button(i18n::tr_lit("Darla vuelta"));
            if (turned || about) {
                if (!rar.turning) push_undo("route_arrow_turn"); // (one step for a whole pull)
                rar.turning = turned;
                o->rotation_deg.x = rar_yaw(about ? yaw + 180.0 : yaw);
                rar_moved(*o);
            }
            if (turn_end) rar.turning = false;
            if (about || turn_end) rar_show(sel);
            const bool on = rar.pick && rar.moving == sel;
            if (ImGui::Button(on ? i18n::tr_lit("Dejarla donde está (Esc)") : i18n::tr_lit("Moverla con un clic"))) {
                rar.pick = !on, rar.moving = on ? 0 : sel, rar.flip = false;
                if (rar.pick) lc.click = false, st.pick = StreetTools::none;
            }
            ImGui::SameLine();
            if (ImGui::Button(i18n::tr_lit("Borrarla"))) {
                rar.pushed = false;
                rar_undo("route_arrow_del");
                rar.gone = {sel};
                rar.taking = true;
                rar.job.reset();
                rar.said.clear();
                rar.n_gone = rar.n_more = 0;
                rar.i = 0;
                rar.n_obj = scene_places.size();
                rar.step = RouteArrows::take;
                rar.edit_dirty = false;
            }
        }
        ImGui::EndDisabled();
        ImGui::End();
    };
    auto rar_draw = [&]() {
        namespace i18n = omsi::ui::i18n;
        if (cfg.beamng) return;
        rar_tick();
        // its entries in the main menu (ImGui adds to a menu of the same name that was drawn already in this picture)
        if (const auto* bar = ImGui::FindWindowByName("##MainMenuBar"); bar && bar->Active && ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu(i18n::tr_lit("Herramientas"))) {
                ImGui::MenuItem(i18n::tr_lit("Flechas de ruta..."), nullptr, &rar.open);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", i18n::tr_lit("Las flechas que guían al chofer en el juego: ponerlas para un recorrido del mapa, de a una, cambiarlas o quitarlas."));
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu(i18n::tr_lit("Vista"))) {
                if (ImGui::MenuItem(i18n::tr_lit("Flechas de ruta"), nullptr, !rar.hidden)) rar_set_hidden(!rar.hidden);
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }
        if (rar.open) rar_window();
        else if (rar.edit_dirty) rar_text_done();
        rar_pick_view();
    };
