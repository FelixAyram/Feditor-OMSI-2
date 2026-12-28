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
        std::vector<std::string> line_names; // las líneas del mapa, sin repetir
        std::string line;            // la línea elegida (paso 1)
        char q_line[64] = {};        // buscador de líneas
        char q_trip[64] = {};        // buscador de recorridos y destinos (paso 2)
    } duty_ui;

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
        ai_build_quiet = true;
        ai_build(p[0], p[1]);
        ai_build_quiet = false;
        std::set<std::pair<std::int32_t, std::int32_t>> own; // (the track's lanes)
        for (const auto& e : trip_lanes(v.trip)) {
            if (own.size() >= 12 || e.second < 0) break;
            own.insert(e);
        }
        float best = 1e9f, bx = 0.f, by = 0.f, bz = 0.f, bh = 0.f;
        for (const auto& ap : ai_net.paths) {
            const bool mine = own.count({ap.owner, ap.path_index}) != 0;
            if (!own.empty() && !mine && best < 20.f) continue;
            for (std::size_t k = 0; k + 1 < ap.pts.size(); ++k) {
                const float d = std::hypot(ap.pts[k][0] - p[0], ap.pts[k][1] - p[1]) + (mine || own.empty() ? 0.f : 30.f);
                if (d >= best) continue;
                best = d;
                bx = ap.pts[k][0], by = ap.pts[k][1], bz = ap.pts[k][2];
                const float way = ap.dir == 1 ? -1.f : 1.f;
                bh = std::atan2((ap.pts[k + 1][0] - ap.pts[k][0]) * way, (ap.pts[k + 1][1] - ap.pts[k][1]) * way) * 57.29578f;
            }
        }
        ai_net = std::move(keep);
        if (best > 55.f) return; // (its street is still loading)
        // Arrimar al cordón: OMSI sube gente si el centro del bus está a menos de 2 m de costado de la parada.
        // Se corre el bus hacia la parada hasta 1,6 m de costado (sólo si el carril queda entre 1,6 y 6 m).
        {
            const float hr = bh * 0.0174533f, rx = std::cos(hr), ry = -std::sin(hr);
            const float lat = (p[0] - bx) * rx + (p[1] - by) * ry;
            if (std::fabs(lat) > 1.6f && std::fabs(lat) < 6.f) {
                const float s = lat - std::copysign(1.6f, lat);
                bx += rx * s;
                by += ry * s;
            }
        }
        teleport_driven_bus(bx, by, bz, bh);
        duty_place.on = false;
        duty_place.hold = true;
        static const bool drive = std::getenv("FEDITOR_DUTY_DRIVE") != nullptr; // (test: the AI drives the trip)
        if (drive && trip_load(duty_place.index)) {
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
        if (!offered && bus_drive_active && omsi::tt::global_tt_man().ensure_loaded(cfg.global.root) && !omsi::tt::global_tt_man().data.trips.empty()) {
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
                    if (ch.line == line && ch.stop_count > 1 && ch.departure_s >= from && (!best || ch.departure_s < best->departure_s)) best = &ch;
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
    };

    // Lee las líneas, recorridos y viajes del mapa (TTData) y arma la lista de líneas.
    auto duty_refresh = [&]() {
        duty_ui.list = omsi::duty::choices();
        duty_ui.line_names.clear();
        for (const auto& c : duty_ui.list)
            if (std::find(duty_ui.line_names.begin(), duty_ui.line_names.end(), c.line) == duty_ui.line_names.end())
                duty_ui.line_names.push_back(c.line);
        duty_ui.pick = -1;
        if (std::find(duty_ui.line_names.begin(), duty_ui.line_names.end(), duty_ui.line) == duty_ui.line_names.end())
            duty_ui.line.clear();
    };

    auto duty_draw = [&]() {
        if (!omsi::duty::panel_open()) return;
        if (!ImGui::Begin((std::string(omsi::ui::i18n::tr_lit("Elegir línea")) + "###duty_panel").c_str(), &omsi::duty::panel_open(),
                          ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        if (duty_ui.list.empty() && omsi::tt::global_tt_man().ensure_loaded(cfg.global.root)) duty_refresh(); // (la primera vez que se abre)
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Actualizar lista"))) duty_refresh();
        ImGui::SameLine();
        ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("Viajes del mapa: "));
        ImGui::SameLine();
        ImGui::Text("%d", static_cast<int>(duty_ui.list.size()));
        if (duty_ui.list.empty()) {
            ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("El mapa no tiene TTData cargado (o no trae viajes)."));
        }
        // Dos pasos: primero la línea (con buscador), después su recorrido y viaje (con buscador y la hora de salida).
        // Con muchas líneas (X10) una sola lista de todos los viajes es incómoda.
        auto contains_ci = [](const std::string& hay, const char* needle) {
            if (!needle || !*needle) return true;
            auto low = [](std::string s) {
                for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return s;
            };
            return low(hay).find(low(needle)) != std::string::npos;
        };
        ImGui::SetNextItemWidth(260.f);
        ImGui::InputTextWithHint("##duty_qline", omsi::ui::i18n::tr_lit("buscar línea"), duty_ui.q_line, sizeof duty_ui.q_line);
        ImGui::SetNextItemWidth(420.f);
        if (ImGui::BeginCombo(omsi::ui::i18n::tr_lit("Línea"), duty_ui.line.empty() ? omsi::ui::i18n::tr_lit("(elegir)") : duty_ui.line.c_str())) {
            for (const auto& name : duty_ui.line_names) {
                if (!contains_ci(name, duty_ui.q_line)) continue;
                if (ImGui::Selectable(name.c_str(), name == duty_ui.line)) {
                    duty_ui.line = name;
                    duty_ui.pick = -1;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetNextItemWidth(260.f);
        ImGui::InputTextWithHint("##duty_qtrip", omsi::ui::i18n::tr_lit("buscar recorrido o destino"), duty_ui.q_trip, sizeof duty_ui.q_trip);
        ImGui::SetNextItemWidth(420.f);
        auto label = [&](const omsi::duty::Choice& c) {
            const int sec = static_cast<int>(c.departure_s < 0.0 ? 0.0 : c.departure_s);
            char hm[8];
            std::snprintf(hm, sizeof hm, "%02d:%02d", (sec / 3600) % 24, (sec % 3600) / 60);
            return "rec " + c.tour + " · " + c.trip + " → " + c.terminus + (c.departure_s >= 0.0 ? std::string(" · ") + hm : std::string());
        };
        const std::string preview = (duty_ui.pick >= 0 && duty_ui.pick < static_cast<int>(duty_ui.list.size()))
                                        ? label(duty_ui.list[static_cast<std::size_t>(duty_ui.pick)])
                                        : std::string(omsi::ui::i18n::tr_lit("(elegir)"));
        if (ImGui::BeginCombo(omsi::ui::i18n::tr_lit("Recorrido y viaje"), preview.c_str())) {
            for (int i = 0; i < static_cast<int>(duty_ui.list.size()); ++i) {
                const auto& c = duty_ui.list[static_cast<std::size_t>(i)];
                if (c.line != duty_ui.line) continue;
                const std::string text = label(c);
                if (!contains_ci(text, duty_ui.q_trip)) continue;
                if (ImGui::Selectable(text.c_str(), i == duty_ui.pick)) duty_ui.pick = i;
            }
            ImGui::EndCombo();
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
            ImGui::Text("%s · %s → %s", v.line.c_str(), v.trip.c_str(), v.destination.c_str());
            ImGui::Text(omsi::ui::i18n::tr_lit("Paradas: %d · próxima: %s"), static_cast<int>(v.stops.size()),
                        (v.next_stop >= 0 && v.next_stop < static_cast<int>(v.stops.size()))
                            ? v.stops[static_cast<std::size_t>(v.next_stop)].name.c_str()
                            : "-");
            if (!v.hof_note.empty()) ImGui::TextColored(ImVec4(1.f, .8f, .3f, 1.f), "%s", v.hof_note.c_str());
        }
        ImGui::End();
    };
    (void)duty_draw; // se llama desde el run loop (map_editor_run_setup_06, junto a rar_draw)
