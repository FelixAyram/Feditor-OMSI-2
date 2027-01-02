    // ===== Viaje del bus del jugador (Feditor 1.38, mod_duty) =====================================================
    // Elegir línea, recorrido y viaje del TTData del mapa; el estado sale por omsi::duty::current() (duty_view.hpp)
    // para pasajeros y minimapa. El reloj del mapa (sim_hour, el mismo del cielo y de la IA) corre con el viaje y
    // puede ponerse en la hora de salida. Pendiente: posiciones de paradas, carteles por .hof, textos en
    // i18n_lit_gen.inc (tr_lit en español por ahora), y poner el bus en la primera parada (no se teletransporta).
    struct DutyPanel {
        int pick = -1;               // índice en la lista de choices() del viaje elegido
        bool at_first = true;        // poner el bus en la primera parada al empezar
        bool set_clock = true;       // al empezar, poner el reloj del mapa en la hora de salida del viaje
        std::vector<omsi::duty::Choice> list;
        std::vector<std::string> line_names; // las líneas del mapa, sin repetir; las del tráfico al final
        std::size_t own_lines = 0;   // cuántas son para manejar (las demás las deja el mapa sólo para la IA)
        std::string line;            // la línea elegida (paso 1)
        bool chosen = false;         // ... y si hay una (vacía: fuera de servicio)
        std::string day, from, to;   // su día (.ttl) y su recorrido
        std::vector<std::string> days;                          // los días de la línea elegida
        std::vector<omsi::duty::Way> ways;                      // sus recorridos ese día, por sentido: el más usado primero
        int unfolded = -1;                                      // de qué sentido se ven los ramales y variantes (celular)
        std::vector<int> times;                                 // los viajes de ese recorrido, por hora
        char q_line[64] = {};        // buscador de líneas
        char q_trip[64] = {};        // buscador de recorridos y destinos (paso 2)
    } duty_ui;

    // What the story (mod_story) shares with the modules before it: where it wants the player, for the navigator; how
    // fast they run; the trip that has just been driven to its end
    struct StoryShared {
        bool goal = false;
        std::string name;
        double wx = 0.0, wy = 0.0; // the map's, whatever the editor's origin is now
        float z = 0.f;
        std::uint64_t gen = 0;
        float run = 6.5f, walk = 2.2f; // m/s on foot
        bool running = false;
        float phone_x = 0.f; // the left edge of the phone while it is open (0: put away)
        int trips = 0, trip_stops = 0; // trips driven to the end so far; of the last one
        float trip_late = 0.f;
    } story_shared;
    struct DutyEnd {
        double since = -1.0, shown = -1.0; // when somebody last got off at the last stop; when the trip was closed
        std::uint64_t run = 0;
        int moved = 0;
        std::string where;
    } duty_end;

    // Un tick por cuadro: el bus del jugador avanza su viaje con la hora del mapa (sim_hour * 3600, s).
    // Posición de una parada por su object_id (editor space, la misma que el bus): sólo exactas, por el índice de
    // objetos (ai_stop_pos, mod_ai_traffic). Las que no tienen su tile cargado quedan sin posición por ahora.
    // Si su objeto no está cargado: el centro de su tile (O(1), exact = false), como trip_stop_position.
    auto duty_stop_pos = [&](std::int32_t id, std::int32_t tile, float out[3], bool& exact) -> bool {
        std::array<float, 3> p{};
        if (ai_stop_pos(id, p)) {
            out[0] = p[0];
            out[1] = p[1];
            out[2] = p[2];
            exact = true;
            return true;
        }
        if (tile < 0 || static_cast<std::size_t>(tile) >= cfg.global.tiles.size()) return false;
        const auto& t = cfg.global.tiles[static_cast<std::size_t>(tile)];
        const auto [rx, ry] = tile_rel(t.grid_x, t.grid_y);
        out[0] = rx + 150.f;
        out[1] = ry + 150.f;
        out[2] = 0.f;
        exact = false;
        return true;
    };

    // The lanes a trip runs over, in order (owner, path): its track, or the links between its stops ({0, -1}: a link the
    // map lacks)
    auto trip_lanes = [&](const std::string& trip) {
        std::vector<std::pair<std::int32_t, std::int32_t>> out;
        const auto& tm = omsi::tt::global_tt_man().data;
        for (const auto& tr : tm.trips) {
            if (_stricmp(tr.name.c_str(), trip.c_str()) != 0) continue;
            for (const auto& tk : tm.tracks)
                if (!tr.track_name.empty() && _stricmp(tk.name.c_str(), tr.track_name.c_str()) == 0) {
                    for (const auto& e : tk.entries) out.emplace_back(e.id, e.path_index);
                    return out;
                }
            for (std::size_t i = 0; i + 1 < tr.stations.size(); ++i) {
                bool found = false;
                for (const auto& l : tm.stn_links) {
                    if (l.from_id != tr.stations[i].object_id || l.to_id != tr.stations[i + 1].object_id) continue;
                    for (const auto& e : l.entries)
                        if (out.empty() || out.back() != std::pair<std::int32_t, std::int32_t>(e.id, e.path_index)) out.emplace_back(e.id, e.path_index);
                    found = true;
                    break;
                }
                if (!found) out.emplace_back(0, -1);
            }
            break;
        }
        return out;
    };
    // The bus to the trip's first stop: to its tile first, and once the stop and its street are loaded onto the lane
    // of the trip's track that passes it, the way the track goes
    struct DutyPlace {
        bool on = false, near_it = false;
        float pad_pedal = 0.f; // a controller's throttle or brake (mod_controllers)
        bool hold = false; // standing at the first stop, its brake on until the driver touches a pedal
        bool itself = false; // the AI drives the trip (asked for by mod_assistant_mcp)
        double since = 0.0, tried = 0.0;
        std::string trip;
        std::size_t index = 0;
    } duty_place;
    auto duty_place_tick = [&]() {
        if (!duty_place.on || !omsi_bus || !bus_drive_active) return;
        const auto v = omsi::duty::current();
        const double now = glfwGetTime();
        if (!v.active || v.trip != duty_place.trip || v.stops.empty() || now - duty_place.since > 90.0) {
            if (now - duty_place.since > 90.0) log::warn("duty: the first stop did not load, the bus stays where it is");
            duty_place.on = false;
            return;
        }
        const auto& st = v.stops.front();
        float p[3]{};
        bool exact = false;
        if (now - duty_place.tried < 0.3) return;
        duty_place.tried = now;
        if (!duty_stop_pos(static_cast<std::int32_t>(st.object_id), st.tile_index, p, exact)) {
            log::warn("duty: no place known for the first stop '" + st.name + "'");
            duty_place.on = false;
            return;
        }
        if (!exact) {
            if (!duty_place.near_it) duty_place.near_it = teleport_driven_bus(p[0], p[1], omsi_bus->z, omsi_bus->heading_deg);
            return;
        }
        AiNet keep = std::move(ai_net);
        ai_net = AiNet{};
        const bool train = oo_is_rail(omsi_bus->oo) != 0;
        ai_build_quiet = true;
        ai_build_walks = train;
        ai_build(p[0], p[1]);
        ai_build_quiet = ai_build_walks = false;
        const auto way = trip_lanes(v.trip);
        std::set<std::pair<std::int32_t, std::int32_t>> own; // (the track's lanes)
        for (const auto& e : way) {
            if (own.size() >= (train ? 40u : 12u) || e.second < 0) break;
            own.insert(e);
        }
        float best = 1e9f, bx = 0.f, by = 0.f, bz = 0.f, bh = 0.f;
        for (const auto& ap : ai_net.paths) {
            if (train != ap.rail) continue;
            const bool mine = own.count({ap.owner, ap.path_index}) != 0;
            // (a track runs both ways: the way of the trip is towards the piece after it)
            bool back = ap.dir == 1;
            if (train && mine)
                if (auto it = std::find(way.begin(), way.end(), std::pair<std::int32_t, std::int32_t>(ap.owner, ap.path_index)); it != way.end() && ++it != way.end())
                    for (const auto& q : ai_net.paths)
                        if (q.owner == it->first && q.path_index == it->second && !q.pts.empty()) {
                            const auto to = [&](const std::array<float, 3>& e) {
                                return (std::min)(std::hypot(q.pts.front()[0] - e[0], q.pts.front()[1] - e[1]), std::hypot(q.pts.back()[0] - e[0], q.pts.back()[1] - e[1]));
                            };
                            back = to(ap.pts.front()) < to(ap.pts.back());
                            break;
                        }
            if (!own.empty() && !mine && best < 20.f) continue;
            for (std::size_t k = 0; k + 1 < ap.pts.size(); ++k) {
                const float d = std::hypot(ap.pts[k][0] - p[0], ap.pts[k][1] - p[1]) + (mine || own.empty() ? 0.f : 30.f);
                if (d >= best) continue;
                best = d;
                bx = ap.pts[k][0], by = ap.pts[k][1], bz = ap.pts[k][2];
                const float s = back ? -1.f : 1.f;
                bh = std::atan2((ap.pts[k + 1][0] - ap.pts[k][0]) * s, (ap.pts[k + 1][1] - ap.pts[k][1]) * s) * 57.29578f;
            }
        }
        ai_net = std::move(keep);
        if (best > 55.f) return; // (its street is still loading)
        // Arrimar al cordón: OMSI sube gente si el centro del bus está a menos de 2 m de costado de la parada.
        // Se corre el bus hacia la parada hasta 1,6 m de costado (sólo si el carril queda entre 1,6 y 6 m).
        {
            const float hr = bh * 0.0174533f, rx = std::cos(hr), ry = -std::sin(hr);
            // (level with the sign first: a lane's points are up to ten metres apart and the bus stood past it)
            const float on = (p[0] - bx) * std::sin(hr) + (p[1] - by) * std::cos(hr);
            // (and its middle 4 m short of it: the front door at the sign, still inside the stop's box)
            // (a train: its front there)
            const float short_ = train ? omsi_bus->doc.bbox_half_y + omsi_bus->doc.bbox_offset_y : 4.f;
            if (std::fabs(on) < 12.f) bx += std::sin(hr) * (on - short_), by += std::cos(hr) * (on - short_);
            const float lat = (p[0] - bx) * rx + (p[1] - by) * ry;
            if (!train && std::fabs(lat) > 1.6f && std::fabs(lat) < 6.f) {
                const float s = lat - std::copysign(1.6f, lat);
                bx += rx * s;
                by += ry * s;
            }
        }
        teleport_driven_bus(bx, by, bz, bh);
        duty_place.on = false;
        duty_place.hold = true;
        static const bool drive = std::getenv("FEDITOR_DUTY_DRIVE") != nullptr; // (test: the AI drives the trip)
        if ((drive || duty_place.itself) && trip_load(duty_place.index)) {
            ai_trip.next = 0; // (it stands at the first stop with its doors open, then goes on)
            trip_stand(*omsi_bus);
            autopilot = BusAutopilot{};
            autopilot.on = autopilot.ai = true;
            autopilot.t = 100.f;
            duty_place.hold = false;
        }
        log::info("duty: the bus is at the first stop '" + st.name + "', " + std::to_string(best) + " m from it");
    };
    auto duty_begin = [&](const omsi::duty::Choice& pick) {
        if (!omsi::duty::start(pick, duty_ui.at_first)) return false;
        auto& stw = panel.imgui_state();
        if (duty_ui.set_clock && pick.departure_s >= 0.0) stw.sim_hour = static_cast<float>(std::fmod(pick.departure_s / 3600.0, 24.0));
        stw.time_running = true; // el viaje necesita la hora corriendo
        duty_place = {};
        duty_place.on = duty_ui.at_first;
        duty_place.since = glfwGetTime();
        duty_place.trip = pick.trip;
        duty_place.index = static_cast<std::size_t>((std::max)(pick.trip_index, 0));
        log::info("duty: trip '" + pick.trip + "' of line '" + pick.line + "' to '" + pick.terminus + "', " + std::to_string(pick.stop_count) + " stops, leaves at " + std::to_string(pick.departure_s / 3600.0));
        return true;
    };

    auto duty_tick = [&]() {
        // Se ofrece una vez: al empezar a manejar en un mapa con horarios, se abre «Elegir línea…» (no se vuelve a abrir
        // si el jugador la cierra).
        static bool offered = false;
        if (!offered && bus_drive_active && !play_shared.on && omsi::tt::global_tt_man().ensure_loaded(cfg.global.root) && !omsi::tt::global_tt_man().data.trips.empty()) {
            offered = true;
            omsi::duty::panel_open() = true;
        }
        // Test hook: FEDITOR_DUTY_TRIP=<seconds>:<line>[:<hour>][;<seconds>:<line>...] - that line's first trip from that hour on
        static const std::string s_hook = [] { const char* e = std::getenv("FEDITOR_DUTY_TRIP"); return std::string(e ? e : ""); }();
        static std::size_t s_hook_at = 0;
        static double s_hook_t0 = -1.0;
        if (s_hook_at < s_hook.size() && bus_drive_active && omsi_bus && omsi::tt::global_tt_man().ensure_loaded(cfg.global.root)) {
            if (s_hook_t0 < 0.0) s_hook_t0 = glfwGetTime();
            const std::size_t end = (std::min)(s_hook.find(';', s_hook_at), s_hook.size());
            const std::string one = s_hook.substr(s_hook_at, end - s_hook_at);
            const std::size_t c1 = one.find(':'), c2 = c1 == std::string::npos ? c1 : one.find(':', c1 + 1);
            if (c1 == std::string::npos) s_hook_at = s_hook.size();
            else if (glfwGetTime() - s_hook_t0 >= std::atof(one.c_str())) {
                s_hook_at = end + 1;
                const std::string line = one.substr(c1 + 1, c2 == std::string::npos ? c2 : c2 - c1 - 1);
                const double from = c2 == std::string::npos ? 0.0 : std::atof(one.c_str() + c2 + 1) * 3600.0;
                const omsi::duty::Choice* best = nullptr;
                const auto list = omsi::duty::choices();
                for (const auto& ch : list)
                    if ((ch.line == line || ch.number == line) && ch.stop_count > 1 && ch.departure_s >= from && (!best || ch.departure_s < best->departure_s)) best = &ch;
                if (best) {
                    omsi::duty::panel_open() = false;
                    static const bool here = std::getenv("FEDITOR_DUTY_HERE") != nullptr; // (test: the bus stays where it is, off the way)
                    if (here) duty_ui.at_first = false;
                    duty_begin(*best);
                } else log::warn("duty: no trip of line '" + line + "'");
            }
        }
        // Test hook: FEDITOR_DUTY_SWAP=<seconds>:<.bus> - another bus then; the trip goes on in it
        static const char* s_swap = std::getenv("FEDITOR_DUTY_SWAP");
        if (s_swap && s_hook_t0 >= 0.0 && glfwGetTime() - s_hook_t0 >= std::atof(s_swap)) {
            if (const char* file = std::strchr(s_swap, ':')) {
                log::info(std::string("duty: another bus, ") + (file + 1));
                request_spawn_omsi_bus(omsi::path_text(cfg.omsi_root / std::string(file + 1)));
            }
            s_swap = nullptr;
        }
        if (!omsi_bus || !omsi_bus->oo) return;
        duty_place_tick();
        if (duty_place.hold) { // (left in gear it creeps away from the people getting on)
            const auto down = [&](int k) { return glfwGetKey(window, k) == GLFW_PRESS; };
            const bool pedal = bus_inputs.held("throttle") || bus_inputs.held("brake") || oo_arrow_was[0] || oo_arrow_was[1] || down(GLFW_KEY_KP_8) || down(GLFW_KEY_KP_2) || down(GLFW_KEY_W);
            if (pedal || mouse_drive.on || autopilot.on || !bus_drive_active || duty_place.pad_pedal > 0.05f) {
                duty_place.hold = false;
                if (!mouse_drive.on && !autopilot.on) oo_set_analog(omsi_bus->oo, 0, 0.f, 0.f, 0.f);
            } else {
                oo_set_analog(omsi_bus->oo, 1, 0.f, 0.5f, 0.f);
            }
        }
        const double day_time = static_cast<double>(panel.imgui_state().sim_hour) * 3600.0;
        omsi::duty::tick(omsi_bus->oo, day_time, omsi_bus->x, omsi_bus->y, omsi_bus->z, duty_stop_pos);
        // At the last stop the trip ends by itself: once everybody has got off, the bus goes away from there, or
        // nobody gets off any more
        const auto v = omsi::duty::current();
        const double now = glfwGetTime();
        if (!v.active || !v.done || duty_end.run != v.run) duty_end.since = -1.0, duty_end.run = v.run;
        if (!v.active || !v.done) return;
        if (duty_end.since < 0.0 || duty_end.moved != bus_riders_moved) duty_end.since = now, duty_end.moved = bus_riders_moved;
        const double quiet = now - duty_end.since;
        if (quiet < 4.0 || (bus_riders > 0 && v.at_stop && quiet < 45.0)) return;
        log::info("duty: trip '" + v.trip + "' ended at the last stop, " + std::to_string(bus_riders) + " still in the bus");
        duty_end.where = v.destination.empty() && !v.stops.empty() ? v.stops.back().name : v.destination;
        duty_end.shown = now;
        duty_end.since = -1.0;
        ++story_shared.trips;
        story_shared.trip_stops = static_cast<int>(v.stops.size());
        story_shared.trip_late = v.delay_s;
        omsi::duty::stop();
    };

    // Over the picture while driving: somebody wants to get off, and the trip that has just ended
    auto duty_signs = [&]() {
        if (!omsi_bus || !bus_drive_active) return;
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const auto sign = [&](const std::string& said, float y, ImU32 back, ImU32 ink) {
            const std::string s = omsi::text::on_screen(said);
            const float size = ImGui::GetFontSize() * 1.2f;
            const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.f, s.c_str());
            const ImVec2 p(vp->Pos.x + (vp->Size.x - ts.x) * 0.5f, vp->Pos.y + y);
            fg->AddRectFilled(ImVec2(p.x - 16.f, p.y - 8.f), ImVec2(p.x + ts.x + 16.f, p.y + ts.y + 8.f), back, 8.f);
            fg->AddText(ImGui::GetFont(), size, p, ink, s.c_str());
        };
        if (bus_alighting > 0 && !(play_shared.on && panel.imgui_state().gfx.minimap)) // (playing, the map says it: a bell on the stop)
            sign(std::string(omsi::ui::i18n::tr_lit("Parada solicitada")) + "  (" + std::to_string(bus_alighting) + ")", 96.f, IM_COL32(196, 32, 32, 230), IM_COL32(255, 255, 255, 255));
        if (duty_end.shown >= 0.0 && glfwGetTime() - duty_end.shown < 10.0)
            sign(std::string(omsi::ui::i18n::tr_lit("Viaje terminado")) + (duty_end.where.empty() ? "" : "  -  " + duty_end.where), 144.f, IM_COL32(24, 110, 60, 230), IM_COL32(255, 255, 255, 255));
    };

    // Lee las líneas, recorridos y viajes del mapa (TTData) y arma las listas de la ventana: línea, día, recorrido, hora.
    // (2 antes que 10, y lo que no tiene número al final)
    auto duty_less = [](const std::string& a, const std::string& b) {
        if (a.empty() != b.empty()) return b.empty();
        const auto digit = [](char c) { return c >= '0' && c <= '9'; };
        std::size_t i = 0, j = 0;
        while (i < a.size() && j < b.size()) {
            if (digit(a[i]) && digit(b[j])) {
                while (i + 1 < a.size() && a[i] == '0' && digit(a[i + 1])) ++i;
                while (j + 1 < b.size() && b[j] == '0' && digit(b[j + 1])) ++j;
                std::size_t p = i, q = j;
                while (p < a.size() && digit(a[p])) ++p;
                while (q < b.size() && digit(b[q])) ++q;
                if (p - i != q - j) return p - i < q - j;
                if (const int c = a.compare(i, p - i, b, j, q - j); c != 0) return c < 0;
                i = p, j = q;
                continue;
            }
            const int x = std::tolower(static_cast<unsigned char>(a[i])), y = std::tolower(static_cast<unsigned char>(b[j]));
            if (x != y) return digit(a[i]) != digit(b[j]) ? digit(a[i]) : x < y;
            ++i, ++j;
        }
        return a.size() - i < b.size() - j;
    };
    auto duty_pick_time = [&]() { // the next one to leave by the map's clock, else the first
        duty_ui.times.clear();
        for (int i = 0; i < static_cast<int>(duty_ui.list.size()); ++i) {
            const auto& c = duty_ui.list[static_cast<std::size_t>(i)];
            if (c.number == duty_ui.line && c.line == duty_ui.day && c.from == duty_ui.from && c.terminus == duty_ui.to) duty_ui.times.push_back(i);
        }
        const auto at = [&](int i) { return duty_ui.list[static_cast<std::size_t>(i)].departure_s; };
        std::stable_sort(duty_ui.times.begin(), duty_ui.times.end(), [&](int a, int b) { return at(a) < at(b); });
        duty_ui.pick = duty_ui.times.empty() ? -1 : duty_ui.times.front();
        const double now = static_cast<double>(panel.imgui_state().sim_hour) * 3600.0;
        for (const int i : duty_ui.times)
            if (at(i) >= now) {
                duty_ui.pick = i;
                break;
            }
    };
    auto duty_pick_day = [&]() { // the routes of the line that day; the one chosen stays if it still runs
        duty_ui.ways.clear();
        for (const auto& c : duty_ui.list)
            if (c.number == duty_ui.line && c.line == duty_ui.day) {
                auto it = std::find_if(duty_ui.ways.begin(), duty_ui.ways.end(), [&](const auto& w) { return w.from == c.from && w.to == c.terminus; });
                if (it == duty_ui.ways.end()) {
                    it = duty_ui.ways.insert(it, omsi::duty::Way{});
                    it->from = c.from, it->to = c.terminus;
                }
                ++it->trips;
                if (c.stop_count > static_cast<int>(it->stops.size())) it->stops = omsi::duty::stop_names(c.trip_index);
            }
        duty_ui.unfolded = -1;
        std::sort(duty_ui.ways.begin(), duty_ui.ways.end(), [&](const auto& a, const auto& b) { return a.to != b.to ? duty_less(a.to, b.to) : duty_less(a.from, b.from); });
        omsi::duty::sort_ways(duty_ui.ways);
        if (!duty_ui.ways.empty() && std::none_of(duty_ui.ways.begin(), duty_ui.ways.end(), [&](const auto& w) { return w.from == duty_ui.from && w.to == duty_ui.to; }))
            duty_ui.from = duty_ui.ways.front().from, duty_ui.to = duty_ui.ways.front().to;
        duty_pick_time();
    };
    auto duty_pick_line = [&]() {
        duty_ui.days.clear();
        for (const auto& c : duty_ui.list)
            if (c.number == duty_ui.line && std::find(duty_ui.days.begin(), duty_ui.days.end(), c.line) == duty_ui.days.end()) duty_ui.days.push_back(c.line);
        if (!duty_ui.days.empty() && std::find(duty_ui.days.begin(), duty_ui.days.end(), duty_ui.day) == duty_ui.days.end()) duty_ui.day = duty_ui.days.front();
        duty_pick_day();
    };
    auto duty_refresh = [&]() {
        duty_ui.list = omsi::duty::choices();
        duty_ui.line_names.clear();
        for (const auto& c : duty_ui.list) duty_ui.line_names.push_back(c.number);
        std::sort(duty_ui.line_names.begin(), duty_ui.line_names.end(), duty_less);
        duty_ui.line_names.erase(std::unique(duty_ui.line_names.begin(), duty_ui.line_names.end()), duty_ui.line_names.end());
        {
            std::unordered_set<std::string> own;
            for (const auto& c : duty_ui.list)
                if (!c.ai_only) own.insert(c.number);
            const auto mid = std::stable_partition(duty_ui.line_names.begin(), duty_ui.line_names.end(), [&](const std::string& l) { return own.count(l) > 0; });
            duty_ui.own_lines = static_cast<std::size_t>(mid - duty_ui.line_names.begin());
            if (duty_ui.own_lines == 0) duty_ui.own_lines = duty_ui.line_names.size(); // (un mapa que no marca ninguna: no dice nada)
        }
        duty_ui.pick = -1;
        duty_ui.chosen = duty_ui.chosen && std::find(duty_ui.line_names.begin(), duty_ui.line_names.end(), duty_ui.line) != duty_ui.line_names.end();
        if (!duty_ui.chosen && duty_ui.line_names.size() == 1) duty_ui.line = duty_ui.line_names.front(), duty_ui.chosen = true;
        if (duty_ui.chosen) duty_pick_line();
    };

    auto duty_draw = [&]() {
        if (!omsi::duty::panel_open()) return;
        static std::string fitted; // (the height fits again when a line is picked: its button to start was left out below)
        static float fitted_w = 0.f;
        if (const std::string now = duty_ui.chosen ? duty_ui.line : std::string(); now != fitted) {
            if (!now.empty() && fitted_w > 1.f) ImGui::SetNextWindowSize(ImVec2(fitted_w, 0.f));
            fitted = now;
        }
        if (!ImGui::Begin((std::string(omsi::ui::i18n::tr_lit("Elegir línea")) + "###duty_panel").c_str(), &omsi::duty::panel_open(),
                          ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        fitted_w = ImGui::GetWindowWidth();
        if (duty_ui.list.empty() && omsi::tt::global_tt_man().ensure_loaded(cfg.global.root)) duty_refresh(); // (la primera vez que se abre)
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Actualizar lista"))) duty_refresh();
        ImGui::SameLine();
        ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("Viajes del mapa: "));
        ImGui::SameLine();
        ImGui::Text("%d", static_cast<int>(duty_ui.list.size()));
        if (duty_ui.list.empty()) {
            ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("El mapa no tiene TTData cargado (o no trae viajes)."));
        }
        // De a un paso: la línea, el día (si el mapa separa los días), el recorrido y la hora de salida.
        auto contains_ci = [](const std::string& hay, const char* needle) {
            if (!needle || !*needle) return true;
            auto low = [](std::string s) {
                for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return s;
            };
            return low(hay).find(low(needle)) != std::string::npos;
        };
        const auto line_text = [](const std::string& s) { return s.empty() ? omsi::ui::i18n::tr_lit("Fuera de servicio") : s.c_str(); };
        const auto way_text = [](const std::string& from, const std::string& to) { return from.empty() ? to : from + " → " + to; };
        const auto time_text = [](const omsi::duty::Choice& c) {
            char hm[8] = "--:--";
            const int sec = static_cast<int>(c.departure_s);
            if (c.departure_s >= 0.0) std::snprintf(hm, sizeof hm, "%02d:%02d", (sec / 3600) % 24, (sec % 3600) / 60);
            return std::string(hm) + "  ·  " + c.tour + "  ·  " + c.trip;
        };
        // (each step's list: what it shows, its entries, and what a click on one does)
        const auto step = [&](const char* name, const std::string& shown, int n, const auto& text, const auto& is_on, const auto& take) {
            ImGui::SetNextItemWidth(420.f);
            if (!ImGui::BeginCombo(name, omsi::text::on_screen(shown).c_str(), ImGuiComboFlags_HeightLarge)) return;
            int taken = -1;
            for (int i = 0; i < n; ++i) {
                const std::string s = text(i);
                if (s.empty()) continue;
                ImGui::PushID(i);
                const bool on = is_on(i);
                if (ImGui::Selectable(omsi::text::on_screen(s).c_str(), on)) taken = i;
                if (on && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(0.5f);
                ImGui::PopID();
            }
            ImGui::EndCombo();
            if (taken >= 0) take(static_cast<std::size_t>(taken));
        };
        const char* const none = omsi::ui::i18n::tr_lit("(elegir)");
        const auto at = [](int i) { return static_cast<std::size_t>(i); };
        ImGui::SetNextItemWidth(260.f);
        ImGui::InputTextWithHint("##duty_qline", omsi::ui::i18n::tr_lit("buscar línea"), duty_ui.q_line, sizeof duty_ui.q_line);
        step(omsi::ui::i18n::tr_lit("Línea"), duty_ui.chosen ? line_text(duty_ui.line) : none, static_cast<int>(duty_ui.line_names.size()),
             [&](int i) {
                 const std::string s = line_text(duty_ui.line_names[at(i)]);
                 if (!contains_ci(s, duty_ui.q_line)) return std::string();
                 return at(i) < duty_ui.own_lines ? s : s + "  ·  " + omsi::ui::i18n::tr_lit("sólo de la IA");
             },
             [&](int i) { return duty_ui.chosen && duty_ui.line_names[at(i)] == duty_ui.line; },
             [&](std::size_t i) { duty_ui.line = duty_ui.line_names[i], duty_ui.chosen = true, duty_ui.q_trip[0] = 0, duty_pick_line(); });
        if (duty_ui.chosen) {
            if (duty_ui.days.size() > 1)
                step(omsi::ui::i18n::tr_lit("Día"), duty_ui.day, static_cast<int>(duty_ui.days.size()), [&](int i) { return duty_ui.days[at(i)]; },
                     [&](int i) { return duty_ui.days[at(i)] == duty_ui.day; }, [&](std::size_t i) { duty_ui.day = duty_ui.days[i], duty_pick_day(); });
            if (duty_ui.ways.size() > 8) {
                ImGui::SetNextItemWidth(260.f);
                ImGui::InputTextWithHint("##duty_qtrip", omsi::ui::i18n::tr_lit("buscar recorrido o destino"), duty_ui.q_trip, sizeof duty_ui.q_trip);
            }
            // by direction: the route most trips run, its branches and variants folded under it
            ImGui::SetNextItemWidth(420.f);
            if (ImGui::BeginCombo(omsi::ui::i18n::tr_lit("Recorrido"), omsi::text::on_screen(way_text(duty_ui.from, duty_ui.to)).c_str(), ImGuiComboFlags_HeightLarge)) {
                int taken = -1;
                const auto& ways = duty_ui.ways;
                const auto entry = [&](std::size_t i) {
                    const auto& w = ways[i];
                    char n[48];
                    std::snprintf(n, sizeof n, omsi::ui::i18n::tr_lit("%d viajes"), w.trips);
                    const bool on = w.from == duty_ui.from && w.to == duty_ui.to;
                    ImGui::PushID(static_cast<int>(i));
                    if (ImGui::Selectable((omsi::text::on_screen(way_text(w.from, w.to)) + "  ·  " + n).c_str(), on)) taken = static_cast<int>(i);
                    if (on && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(0.5f);
                    ImGui::PopID();
                };
                for (std::size_t a = 0, b = 0; a < ways.size(); a = b) {
                    b = a + 1;
                    while (b < ways.size() && ways[b].group == ways[a].group) ++b;
                    if (duty_ui.q_trip[0]) { // (searched: all that match)
                        for (std::size_t i = a; i < b; ++i)
                            if (contains_ci(way_text(ways[i].from, ways[i].to), duty_ui.q_trip)) entry(i);
                        continue;
                    }
                    ImGui::PushID(ways[a].group);
                    ImGui::SeparatorText(("→ " + omsi::text::on_screen(ways[a].to)).c_str());
                    ImGui::PopID();
                    entry(a);
                    if (b - a < 2) continue;
                    bool inside = false;
                    for (std::size_t i = a + 1; i < b; ++i) inside = inside || (ways[i].from == duty_ui.from && ways[i].to == duty_ui.to);
                    char n[96];
                    std::snprintf(n, sizeof n, omsi::ui::i18n::tr_lit("Ramales y variantes: %d"), static_cast<int>(b - a - 1));
                    if (ImGui::IsWindowAppearing()) ImGui::SetNextItemOpen(inside);
                    if (ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<std::intptr_t>(ways[a].group + 1)), ImGuiTreeNodeFlags_SpanAvailWidth, "%s", n)) {
                        for (std::size_t i = a + 1; i < b; ++i) entry(i);
                        ImGui::TreePop();
                    }
                }
                ImGui::EndCombo();
                if (taken >= 0) duty_ui.from = ways[at(taken)].from, duty_ui.to = ways[at(taken)].to, duty_pick_time();
            }
            step(omsi::ui::i18n::tr_lit("Hora de salida"), duty_ui.pick >= 0 && duty_ui.pick < static_cast<int>(duty_ui.list.size()) ? time_text(duty_ui.list[at(duty_ui.pick)]) : std::string(none),
                 static_cast<int>(duty_ui.times.size()), [&](int i) { return time_text(duty_ui.list[at(duty_ui.times[at(i)])]); },
                 [&](int i) { return duty_ui.times[at(i)] == duty_ui.pick; }, [&](std::size_t i) { duty_ui.pick = duty_ui.times[i]; });
        }
        ImGui::Checkbox(omsi::ui::i18n::tr_lit("Empezar en la primera parada"), &duty_ui.at_first);
        ImGui::Checkbox(omsi::ui::i18n::tr_lit("Poner la hora del mapa en la salida del viaje"), &duty_ui.set_clock);
        const auto now = omsi::duty::current();
        const bool can_start = duty_ui.pick >= 0 && duty_ui.pick < static_cast<int>(duty_ui.list.size());
        ImGui::BeginDisabled(!can_start);
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Empezar viaje"))) {
            const auto& pick = duty_ui.list[static_cast<std::size_t>(duty_ui.pick)];
            if (duty_begin(pick)) omsi::duty::panel_open() = false; // (the navigator shows it from here on)
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!now.active);
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Dejar viaje"))) omsi::duty::stop();
        ImGui::EndDisabled();

        const auto v = omsi::duty::current();
        if (v.active) {
            ImGui::Separator();
            ImGui::Text("%s · %s → %s", v.line.c_str(), omsi::text::on_screen(v.trip).c_str(), omsi::text::on_screen(v.destination).c_str());
            ImGui::Text(omsi::ui::i18n::tr_lit("Paradas: %d · próxima: %s"), static_cast<int>(v.stops.size()),
                        (v.next_stop >= 0 && v.next_stop < static_cast<int>(v.stops.size()))
                            ? omsi::text::on_screen(v.stops[static_cast<std::size_t>(v.next_stop)].name).c_str()
                            : "-");
            if (!v.hof_note.empty()) ImGui::TextColored(ImVec4(1.f, .8f, .3f, 1.f), "%s", v.hof_note.c_str());
        }
        ImGui::End();
    };
    (void)duty_draw; // se llama desde el run loop (map_editor_run_setup_06, junto a rar_draw)
