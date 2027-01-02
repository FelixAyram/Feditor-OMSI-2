    // ===== Playing instead of editing (Feditor 1.48) ================================================================
    // The big button «Conducir» of the editor's bar: four ways to play (on foot, one's own car, work, a bus line), each with
    // only what it uses. Playing there is no bar and no panels; everything is chosen in the phone (mod_phone), and Escape
    // only pauses and opens the menu. play_shared (mod_omsi_bus) tells the modules before this one. Off, it costs a look at
    // two flags a frame.
    struct PlayMode {
        bool choosing = false; // the four cards
        int page = 0;          // of the menu: 0 its list, 1 help, 2 the games, 3 leaving with unsaved changes
        bool was_paused = false, cursor = false; // before the menu
        bool fresh = false;    // the page has just come: its first button gets the arrows
        bool with_story = true;
        bool begin = false;    // «Conducir»: as soon as the place is there
        bool keys = true;      // the keys, in the corner
        bool helpers = true, helper_lanes = true; // whether the editor showed its [onlyeditor] things, for the way back
        double since = 0.0, lost = -1.0;
        bool gamepad = false;
    } play;
    static int s_play_again = -1; // the way that was played when another map was opened: it goes on there
    int play_resume = s_play_again;
    s_play_again = -1;
    if (cfg.start_play) play_resume = -3; // (chosen in the start menu: app/start_menu.hpp)
    if (cfg.beamng) play_resume = -1;
    auto play_open_next = [&]() { if (!play_shared.on) s_play_again = -3; }; // «Conducir» on a map of the list: the four cards there
    if (play_resume < 0) ui::set_play_ui(false);
    float play_walker[3] = {};
    minimap_walker = [&]() -> const float* {
        play_walker[0] = walk.x, play_walker[1] = walk.y, play_walker[2] = walk.yaw * 57.29578f;
        return coop_walk_active ? play_walker : nullptr;
    };
    const auto play_online = [&]() { return coop.role() != omsi::coop::Role::None; };
    const auto play_mode_name = [](int m) {
        namespace i18n = omsi::ui::i18n;
        return m == 0 ? i18n::tr_lit("A pie") : m == 1 ? i18n::tr_lit("Coche propio") : m == 2 ? i18n::tr_lit("Trabajo") : i18n::tr_lit("Línea de colectivo");
    };
    auto play_menu_close = [&]() {
        if (!play_shared.menu) return;
        play_shared.menu = false;
        if (!play.was_paused) set_sim_paused(false);
        if (coop_walk_active && play.cursor) {
            coop_walk_cursor = false;
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
            walk.have_mouse = false;
        }
        play.cursor = false;
        ImGui::SetWindowFocus(nullptr);
    };
    // Into a way of playing; from the editor or from another one
    auto play_enter = [&](int mode) {
        namespace i18n = omsi::ui::i18n;
        mode = (std::clamp)(mode, 0, 3);
        auto& st = panel.imgui_state();
        play_menu_close();
        const bool was = play_shared.on;
        if (!story.loaded) story_load();
        play.choosing = false;
        play_shared.on = true, play_shared.mode = mode;
        play.since = glfwGetTime(), play.lost = -1.0;
        ui::set_play_ui(true);
        if (!was) {
            // the editor's helpers are not part of the town (as when driving)
            play.helpers = st.show_onlyeditor_objects, play.helper_lanes = !st.hide_onlyeditor_splines;
            st.show_onlyeditor_objects = false, st.hide_onlyeditor_splines = true;
            st.buses_window = st.show_ai_bus_list = st.options_editor_open = false;
            omsi::duty::panel_open() = false, omsi::duty::story_open() = false;
            if (!play_online()) st.ai_traffic_on = true, st.ai_traffic_cars = (std::max)(st.ai_traffic_cars, 20); // (the phone switches it off)
            panel.clear_selection_props();
            if (mode != 2 && story.on != play.with_story) story.on = play.with_story, story.dirty = true;
        }
        if (mode == 2) { // (work is the story's)
            if (!story.on) story.on = story.dirty = true;
            story.available = true, story.next_offer = story_now() + 12.0;
        } else if (story.job == StoryJob::Offer) story.job = StoryJob::None;
        if (bus_drive_active && sim_paused) set_sim_paused(false);
        if (mode == 0 && bus_drive_active) { // (out of it, beside it)
            const auto& b = *omsi_bus;
            const float h = b.heading_deg / 57.29578f, side = b.doc.bbox_half_x + 0.9f, wx = b.x + std::cos(h) * side, wy = b.y - std::sin(h) * side, wz = b.z;
            exit_bus_drive();
            coop_walk_enter();
            if (coop_walk_active) walk.x = wx, walk.y = wy, walk.z = coop_ground(wx, wy, wz + 3.f), coop_walk_edit = false, walk_from_vehicle = true;
        } else if (!bus_drive_active) {
            if (mode == 1 && omsi_bus) phone_get_in();
            else if (!coop_walk_active) set_sim_paused(false), coop_walk_enter();
        }
        coop_walk_edit = false, drive_resume.valid = false;
        // what comes first is chosen in the phone
        if (mode == 1 && !omsi_bus) story_phone_set(true), story.app = 3;
        else if (mode == 2) story_phone_set(true), story.app = story.rented.empty() && story.owned.empty() ? 3 : 1, phone_ui.seg[3] = story.app == 3 ? 2 : 0;
        else if (mode == 3 && !omsi::duty::current().active) story_phone_set(true), story.app = 2, phone_ui.step = 0, phone_ui.seg[2] = 1;
        story_note(std::string(i18n::tr_lit("Modo")) + ": " + play_mode_name(mode));
        log::info("play: mode " + std::to_string(mode) + (story.on ? ", with the story" : ""));
    };
    auto play_leave = [&]() {
        if (!play_shared.on) return;
        if (story.on) story_save();
        story_phone_set(false);
        play_menu_close();
        set_sim_paused(false);
        play_shared = {};
        s_play_again = -1;
        phone_trip.at = 0;
        if (bus_drive_active) exit_bus_drive();
        coop_walk_exit();
        ui::set_play_ui(false);
        ui::show_editor_ui();
        panel.imgui_state().options_editor_open = false;
        panel.imgui_state().show_onlyeditor_objects = play.helpers, panel.imgui_state().hide_onlyeditor_splines = !play.helper_lanes;
        log::info("play: back to the editor");
    };
    // (asked for in the middle of the phone's own window: done after it)
    int play_wants = -1; // 0..3 a way of playing, 4 the editor
    play_go = [&](int m) { play_wants = m; };
    play_to_editor = [&]() { play_wants = 4; };
    // Escape while playing: never out of the game by itself
    auto play_escape = [&]() {
        auto& st = panel.imgui_state();
        if (ImGui::GetIO().WantTextInput || ui::map_hub::browser_is_open()) return; // (theirs)
        if (st.options_editor_open) {
            st.options_editor_open = false;
            return;
        }
        if (play_shared.menu) {
            if (play.page) play.page = 0, play.fresh = true;
            else play_menu_close();
            return;
        }
        play_shared.menu = true;
        play.page = 0, play.fresh = true;
        play.was_paused = sim_paused;
        if (!play_online()) set_sim_paused(true);
        if (coop_walk_active && !coop_walk_cursor) {
            play.cursor = coop_walk_cursor = true;
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            walk.have_mouse = false;
        }
    };

    // A picture of each way of playing, drawn: someone walking, a car, a parcel, a bus
    const auto play_picture = [](ImDrawList* dl, int i, ImVec2 m, float q, ImU32 ink, ImU32 back) {
        const auto P = [&](float x, float y) { return ImVec2(m.x + x * q, m.y + y * q); };
        const auto box = [&](float x0, float y0, float x1, float y1, ImU32 c, float r) { dl->AddRectFilled(P(x0, y0), P(x1, y1), c, r * q); };
        const auto dot = [&](float x, float y, float r, ImU32 c) { dl->AddCircleFilled(P(x, y), r * q, c); };
        const auto limb = [&](std::initializer_list<ImVec2> v) {
            ImVec2 p[4];
            int n = 0;
            for (const ImVec2& e : v) p[n++] = P(e.x, e.y);
            for (int k = 0; k < n; ++k) dl->AddCircleFilled(p[k], 0.35f * q, ink);
            dl->AddPolyline(p, n, ink, ImDrawFlags_None, 0.7f * q);
        };
        if (i == 0) dot(0.2f, -3.1f, 0.8f, ink), limb({{0.1f, -1.8f}, {-0.1f, 0.6f}, {1.f, 1.8f}, {1.1f, 3.5f}}), limb({{-0.1f, 0.6f}, {-0.6f, 2.f}, {-1.7f, 3.3f}}), limb({{0.1f, -1.6f}, {1.3f, -0.6f}, {2.f, 0.1f}}), limb({{0.1f, -1.6f}, {-1.f, -0.7f}, {-1.2f, 0.4f}});
        else if (i == 1) dl->AddQuadFilled(P(-1.9f, -1.9f), P(1.2f, -1.9f), P(2.5f, 0.f), P(-2.6f, 0.f), ink), dl->AddQuadFilled(P(-1.6f, -1.4f), P(0.9f, -1.4f), P(1.8f, -0.1f), P(-2.f, -0.1f), back), box(-0.5f, -1.6f, -0.1f, 0.f, ink, 0.f), box(-3.6f, -0.1f, 3.6f, 1.7f, ink, 0.7f), dot(-2.f, 1.7f, 1.f, back), dot(2.f, 1.7f, 1.f, back), dot(-2.f, 1.7f, 0.7f, ink), dot(2.f, 1.7f, 0.7f, ink);
        else if (i == 2) box(-2.7f, -2.f, 2.7f, 2.8f, ink, 0.5f), box(-0.5f, -2.f, 0.5f, 0.2f, back, 0.f), box(-2.2f, 1.7f, -0.6f, 2.1f, back, 0.1f);
        else box(-3.6f, -2.5f, 3.6f, 1.9f, ink, 0.7f), box(-3.f, -1.8f, -1.2f, -0.1f, back, 0.2f), box(-0.8f, -1.8f, 1.f, -0.1f, back, 0.2f), box(1.4f, -1.8f, 3.f, -0.1f, back, 0.2f), dot(-2.f, 1.9f, 1.f, back), dot(2.f, 1.9f, 1.f, back), dot(-2.f, 1.9f, 0.7f, ink), dot(2.f, 1.9f, 0.7f, ink);
    };
    const auto play_shade = [](float k) {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(8, 10, 14, static_cast<int>(255.f * k)));
    };
    constexpr ImGuiWindowFlags kPlayWin = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse;
    // The four cards
    auto play_draw_choose = [&]() {
        namespace i18n = omsi::ui::i18n;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float fs = ImGui::GetFontSize(), w = (std::min)(fs * 58.f, vp->Size.x * 0.94f), gap = fs * 0.8f, pad = fs * 1.4f;
        play_shade(0.55f);
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(w, 0.f), ImGuiCond_Always);
        if (std::exchange(play.fresh, false)) ImGui::SetNextWindowFocus();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, fs);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, fs * 0.8f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(24, 27, 34, 250));
        int go = -1;
        bool cancel = false;
        if (ImGui::Begin("##play_choose", nullptr, kPlayWin)) {
            ImFont* strong = ui::ui_font_strong() ? ui::ui_font_strong() : ImGui::GetFont();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 t = ImGui::GetCursorScreenPos();
            dl->AddText(strong, fs * 1.7f, t, IM_COL32(244, 246, 250, 255), i18n::tr_lit("¿Cómo querés jugar?"));
            ImGui::Dummy(ImVec2(1.f, fs * 2.6f));
            const char* what[4] = {i18n::tr_lit("Caminá por la ciudad, pedí viajes y buscá lugares en el celular."), i18n::tr_lit("Elegí un coche, una moto o una bici y manejá libre."),
                                   i18n::tr_lit("Llevá pasajeros, comida y paquetes. Ganás plata y comprás tus vehículos."), i18n::tr_lit("Hacé un recorrido con sus paradas, sus pasajeros y su horario.")};
            const ImU32 col[4] = {IM_COL32(44, 132, 118, 255), IM_COL32(44, 104, 196, 255), IM_COL32(196, 112, 40, 255), IM_COL32(180, 58, 62, 255)};
            const float cw = (w - pad * 2.f - gap * 3.f) * 0.25f, ch = fs * 15.f;
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            for (int i = 0; i < 4; ++i) {
                const ImVec2 p(p0.x + (cw + gap) * static_cast<float>(i), p0.y), c(p.x + cw, p.y + ch);
                ImGui::SetCursorScreenPos(p);
                ImGui::PushID(i);
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(40, 44, 54, 255));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(52, 57, 70, 255));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(60, 66, 80, 255));
                if (ImGui::Button("##card", ImVec2(cw, ch))) go = i;
                ImGui::PopStyleColor(3);
                ImGui::PopID();
                dl->AddRectFilled(ImVec2(p.x + 4.f, p.y + 4.f), ImVec2(c.x - 4.f, p.y + fs * 7.f), col[i], fs * 0.6f);
                play_picture(dl, i, ImVec2((p.x + c.x) * 0.5f, p.y + fs * 3.6f), fs * 0.62f, IM_COL32(255, 255, 255, 255), col[i]);
                dl->AddText(strong, fs * 1.1f, ImVec2(p.x + fs * 0.7f, p.y + fs * 7.8f), IM_COL32(244, 246, 250, 255), play_mode_name(i), nullptr, cw - fs * 1.2f);
                dl->AddText(ImGui::GetFont(), fs * 0.88f, ImVec2(p.x + fs * 0.7f, p.y + fs * 10.6f), IM_COL32(176, 183, 198, 255), what[i], nullptr, cw - fs * 1.2f);
            }
            ImGui::SetCursorScreenPos(p0);
            ImGui::Dummy(ImVec2(w - pad * 2.f, ch));
            ImGui::Spacing();
            ImGui::Checkbox(i18n::tr_lit("Con la historia: plata, hambre, casa y vehículos propios (el trabajo siempre la usa)"), &play.with_story);
            ImGui::TextDisabled("%s", i18n::tr_lit("Jugando: Tab abre el celular, Enter sube y baja del vehículo, Esc pausa y abre el menú."));
            if (ImGui::Button(i18n::tr_lit("Cancelar"), ImVec2(fs * 9.f, fs * 2.f))) cancel = true;
            cancel = cancel || (!ImGui::GetIO().WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)));
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
        if (go >= 0) play_enter(go);
        else if (cancel) play.choosing = false;
    };
    // Where to begin: the map's entry points, asked when a map is opened and by «Conducir»
    struct PlaySpots {
        bool open = false, ready = false, here = false, fresh = false;
        std::size_t entry = 0; // of the map that is being opened
        ui::map_hub::Request req;
        std::vector<std::pair<std::size_t, std::string>> list;
        std::string map;
        char find[64] = {};
    } play_spots;
    const auto play_spots_fill = [&](const std::vector<map::EntryPoint>& v, std::string name) {
        play_spots.list.clear();
        for (std::size_t i = 0; i < v.size(); ++i) play_spots.list.emplace_back(i, v[i].name.empty() ? std::to_string(v[i].id) : omsi::text::on_screen(v[i].name));
        play_spots.map = std::move(name), play_spots.find[0] = 0;
        play_spots.open = play_spots.fresh = true;
    };
    auto play_spots_ask = [&](ui::map_hub::Request& req) { // true: it waits for the answer
        play_spots.entry = 0;
        if (ui::ui_auto_active() || req.global_cfg.empty()) return false;
        const auto g = map::load_global_map(req.global_cfg);
        if (!g || g->entrypoints.size() < 2) return false;
        play_spots.req = req, play_spots.here = false;
        play_spots_fill(g->entrypoints, omsi::path_utf8(req.global_cfg.parent_path().filename()));
        return true;
    };
    auto play_draw_spots = [&]() {
        namespace i18n = omsi::ui::i18n;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float fs = ImGui::GetFontSize(), w = (std::min)(fs * 34.f, vp->Size.x * 0.94f);
        play_shade(0.55f);
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(w, 0.f), ImGuiCond_Always);
        const bool fresh = std::exchange(play_spots.fresh, false);
        if (fresh) ImGui::SetNextWindowFocus();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(fs * 1.4f, fs * 1.2f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, fs);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, fs * 0.6f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(24, 27, 34, 250));
        int go = -1;
        bool cancel = false, modes = false;
        if (ImGui::Begin("##play_spots", nullptr, kPlayWin)) {
            if (ImFont* f = ui::ui_font_title()) ImGui::PushFont(f);
            ImGui::TextUnformatted(i18n::tr_lit("¿Dónde empezás?"));
            if (ui::ui_font_title()) ImGui::PopFont();
            ImGui::TextDisabled("%s", play_spots.map.c_str());
            ImGui::SetNextItemWidth(-1.f);
            if (fresh) ImGui::SetKeyboardFocusHere();
            ImGui::InputTextWithHint("##find", i18n::tr_lit("Buscar"), play_spots.find, sizeof(play_spots.find));
            const std::string want = omsi::assistant::fold(play_spots.find);
            if (ImGui::BeginChild("##list", ImVec2(0.f, (std::min)(fs * 24.f, vp->Size.y * 0.5f)))) {
                for (const auto& [i, name] : play_spots.list) {
                    if (!want.empty() && omsi::assistant::fold(name).find(want) == std::string::npos) continue;
                    ImGui::PushID(static_cast<int>(i));
                    if (ImGui::Selectable(name.c_str(), false, 0, ImVec2(0.f, fs * 1.7f))) go = static_cast<int>(i);
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
            if (ImGui::Button(i18n::tr_lit("Cancelar"), ImVec2(fs * 9.f, fs * 2.f))) cancel = true;
            if (play_spots.here) {
                ImGui::SameLine();
                if (ImGui::Button(i18n::tr_lit("Acá donde estoy"), ImVec2(fs * 11.f, fs * 2.f))) go = -2;
                ImGui::SameLine();
                if (ImGui::Button(i18n::tr_lit("Otros modos"), ImVec2(fs * 9.f, fs * 2.f))) modes = true;
            }
            cancel = cancel || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
        if (go == -1 && !cancel && !modes) return;
        play_spots.open = false;
        if (cancel) play_spots.req = {};
        else if (modes) play.choosing = play.fresh = true;
        else if (!play_spots.here) play_spots.entry = static_cast<std::size_t>(go), play_spots.ready = true;
        else {
            if (go >= 0 && static_cast<std::size_t>(go) < cfg.global.entrypoints.size()) teleport_camera_to_entrypoint(cfg.global.entrypoints[static_cast<std::size_t>(go)], "play");
            play.begin = true, play.since = glfwGetTime();
        }
    };
    // The keys, see-through in the upper right corner: F10 (or a click with the cursor) folds them
    auto play_draw_keys = [&]() {
        namespace i18n = omsi::ui::i18n;
        if (story.phone || ui::ui_auto_active()) return;
        auto& io = ImGui::GetIO();
        const bool driving = bus_drive_active;
        if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F10, false)) play.keys = !play.keys;
        const std::pair<const char*, const char*> foot[] = {
            {"WASD", i18n::tr_lit("Caminar")}, {"Shift", i18n::tr_lit("Correr")}, {"E", i18n::tr_lit("Subir al vehículo")}, {"E...", i18n::tr_lit("Mantener: parar un taxi")}, {"Tab", i18n::tr_lit("Celular")},
            {"Alt", i18n::tr_lit("Cursor")}, {"1 2 3 4", i18n::tr_lit("Responder")}, {"F12", i18n::tr_lit("Foto")}, {"Esc", i18n::tr_lit("Menú")}};
        const std::pair<const char*, const char*> wheel[] = {
            {i18n::tr_lit("Flechas"), i18n::tr_lit("Manejar")}, {"Enter", i18n::tr_lit("Bajar")}, {"Tab", i18n::tr_lit("Celular")},
            {"1 2 3 4", i18n::tr_lit("Responder")}, {"P", i18n::tr_lit("Pausa")}, {"Esc", i18n::tr_lit("Menú y teclas del vehículo")}};
        const auto* rows = driving ? wheel : foot;
        const int n = driving ? static_cast<int>(std::size(wheel)) : static_cast<int>(std::size(foot));
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float fs = ImGui::GetFontSize(), line = fs * 1.35f, pad = fs * 0.6f;
        float kw = 0.f, tw = 0.f;
        for (int i = 0; i < n; ++i) kw = (std::max)(kw, ImGui::CalcTextSize(rows[i].first).x), tw = (std::max)(tw, ImGui::CalcTextSize(rows[i].second).x);
        const std::string title = std::string(i18n::tr_lit("Controles")) + "  F10";
        const float w = play.keys ? (std::max)(kw + tw + pad * 3.f, ImGui::CalcTextSize(title.c_str()).x + pad * 4.f) : ImGui::CalcTextSize(title.c_str()).x + pad * 4.f;
        const float h = line + pad * 0.6f + (play.keys ? line * static_cast<float>(n) + pad * 0.6f : 0.f);
        // (under the map when that is in this corner)
        const auto& g = panel.imgui_state().gfx;
        const float top = g.minimap && g.minimap_x > 0.6f && g.minimap_y < 0.3f ? g.minimap_px + fs * 8.f : fs;
        const ImVec2 p(vp->Pos.x + vp->Size.x - w - fs, vp->Pos.y + top);
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(14, 16, 21, play.keys ? 150 : 110), fs * 0.5f);
        dl->AddText(ImVec2(p.x + pad, p.y + pad * 0.5f), IM_COL32(236, 239, 245, 235), title.c_str());
        const ImVec2 m(p.x + w - pad * 1.3f, p.y + pad * 0.5f + fs * 0.55f);
        const float a = fs * 0.26f, s = play.keys ? -1.f : 1.f;
        dl->AddTriangleFilled(ImVec2(m.x - a, m.y - a * s * 0.6f), ImVec2(m.x + a, m.y - a * s * 0.6f), ImVec2(m.x, m.y + a * s * 0.8f), IM_COL32(236, 239, 245, 220));
        if (play.keys)
            for (int i = 0; i < n; ++i) {
                const float y = p.y + line + pad * 0.6f + line * static_cast<float>(i);
                dl->AddText(ImVec2(p.x + pad, y), IM_COL32(255, 205, 92, 240), rows[i].first);
                dl->AddText(ImVec2(p.x + pad * 2.f + kw, y), IM_COL32(226, 230, 238, 225), rows[i].second);
            }
        if (const ImVec2 c = io.MousePos; !io.WantCaptureMouse && (!coop_walk_active || coop_walk_cursor) && ImGui::IsMouseClicked(0) && c.x > p.x && c.x < p.x + w && c.y > p.y && c.y < p.y + line + pad * 0.6f) play.keys = !play.keys;
    };
    // Escape's menu
    auto play_draw_menu = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& st = panel.imgui_state();
        play_shade(0.6f);
        if (st.options_editor_open || ui::map_hub::browser_is_open()) return; // (they are in front; closed, the menu is back)
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float fs = ImGui::GetFontSize(), w = play.page == 1 ? fs * 38.f : fs * 24.f;
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2((std::min)(w, vp->Size.x * 0.95f), 0.f), ImVec2((std::min)(w, vp->Size.x * 0.95f), vp->Size.y * 0.92f));
        const bool fresh = std::exchange(play.fresh, false);
        if (fresh) ImGui::SetNextWindowFocus();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(fs * 1.4f, fs * 1.2f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, fs);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, fs * 0.6f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(fs * 0.5f, fs * 0.5f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(24, 27, 34, 250));
        int act = 0;
        if (ImGui::Begin("##play_menu", nullptr, kPlayWin | ImGuiWindowFlags_AlwaysAutoResize)) {
            const auto title = [&](const char* t) {
                if (ImFont* f = ui::ui_font_title()) ImGui::PushFont(f);
                ImGui::TextUnformatted(t);
                if (ui::ui_font_title()) ImGui::PopFont();
                ImGui::Spacing();
            };
            const auto item = [&](const char* t, int k, bool main = false) {
                if (main) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(34, 128, 72, 255)), ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(42, 150, 86, 255)), ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 255, 255, 255));
                if (ImGui::Button(t, ImVec2(-1.f, fs * 2.3f))) act = k;
                if (main) ImGui::PopStyleColor(3);
            };
            if (fresh) ImGui::SetKeyboardFocusHere();
            switch (play.page) {
            case 0:
                item(i18n::tr_lit("Seguir"), 1, true);
                ImGui::TextDisabled("%s  ·  %s%s", play_online() ? i18n::tr_lit("En línea no hay pausa") : i18n::tr_lit("En pausa"), play_mode_name(play_shared.mode), story.on ? (std::string("  ·  ") + story_money(story.money)).c_str() : "");
                item(i18n::tr_lit("Volver al editor"), 2);
                item(i18n::tr_lit("Opciones"), 3);
                item(i18n::tr_lit("Ayuda"), 4);
                item(i18n::tr_lit("Cambiar de mapa"), 5);
                item(i18n::tr_lit("Partidas"), 6);
                item(i18n::tr_lit("Salir de Feditor"), 7);
                break;
            case 1: {
                title(i18n::tr_lit("Ayuda"));
                const std::pair<const char*, const char*> rows[] = {
                    {"Tab", i18n::tr_lit("Celular (en el mando: Back)")},
                    {"Enter, E, F7", i18n::tr_lit("Bajar del vehículo detenido, y subir al que está al lado")},
                    {"WASD, Shift", i18n::tr_lit("A pie: caminar y correr")},
                    {"Alt", i18n::tr_lit("A pie: mostrar u ocultar el cursor")},
                    {i18n::tr_lit("Flechas"), i18n::tr_lit("Manejar. Con el celular abierto y el vehículo quieto, moverse por el celular")},
                    {"Enter / Backspace", i18n::tr_lit("En el celular: elegir / volver (en el mando: A / B)")},
                    {"1, 2, 3, 4", i18n::tr_lit("Responder a pasajeros y pedidos")},
                    {"P", i18n::tr_lit("Pausa mientras manejás")},
                    {"Esc", i18n::tr_lit("Pausa y este menú (en el mando: Start)")},
                };
                if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_SizingFixedFit)) {
                    ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, fs * 9.f);
                    ImGui::TableSetupColumn("t", ImGuiTableColumnFlags_WidthStretch);
                    for (const auto& [k, t] : rows) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(k);
                        ImGui::TableNextColumn();
                        ImGui::PushTextWrapPos(0.f);
                        ImGui::TextUnformatted(t);
                        ImGui::PopTextWrapPos();
                    }
                    ImGui::EndTable();
                }
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextDisabled("%s", i18n::tr_lit("Las teclas del vehículo se ven y se cambian en Opciones. Todo lo demás (trabajos, líneas, vehículos, mapa, hora y clima) está en el celular."));
                ImGui::PopTextWrapPos();
                item(i18n::tr_lit("Volver"), 9);
                break;
            }
            case 2: {
                title(i18n::tr_lit("Partidas"));
                ImGui::PushTextWrapPos(0.f);
                if (!story.on) ImGui::TextUnformatted(i18n::tr_lit("Las partidas son de la historia, y ahora jugás sin ella."));
                else {
                    ImGui::Text("%s: %s", i18n::tr_lit("Partida"), story.slot.empty() ? i18n::tr_lit("sin nombre") : story.slot.c_str());
                    ImGui::Text("%s     %s %d     %s %d", story_money(story.money).c_str(), i18n::tr_lit("Nivel"), story_level(), i18n::tr_lit("Trabajos:"), story.jobs);
                }
                ImGui::PopTextWrapPos();
                if (story.on) item(i18n::tr_lit("Guardar ahora"), 10, true);
                item(story.on ? i18n::tr_lit("Cargar, guardar con nombre o empezar otra") : i18n::tr_lit("Jugar con la historia"), 11);
                item(i18n::tr_lit("Volver"), 9);
                break;
            }
            default:
                title(i18n::tr_lit("Salir de Feditor"));
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextUnformatted(i18n::tr_lit("El mapa tiene cambios sin guardar. La partida ya se guardó."));
                ImGui::PopTextWrapPos();
                item(i18n::tr_lit("Guardar el mapa y salir"), 20, true);
                item(i18n::tr_lit("Salir sin guardar lo último"), 21);
                item(i18n::tr_lit("Cancelar"), 9);
                break;
            }
            if (!ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) act = play.page ? 9 : 1;
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(4);
        const auto page = [&](int p) { play.page = p, play.fresh = true; };
        switch (act) {
        case 1: play_menu_close(); break;
        case 2: play_leave(); break;
        case 3: st.options_editor_open = true; break;
        case 4: page(1); break;
        case 5:
            if (story.on) story_save();
            ui::map_hub::open_browser();
            break;
        case 6: page(2); break;
        case 7:
            if (story.on) story_save();
            if (!view_only && !dirty_tile_keys.empty()) page(3);
            else s_play_again = -2, glfwSetWindowShouldClose(window, GLFW_TRUE); // (what is not in the map yet is asked about on the way out, as always)
            break;
        case 9: page(0); break;
        case 10: story_save(), page(0), story_note(i18n::tr_lit("Partida guardada"), 1); break;
        case 11:
            if (!story.on) story.on = story.dirty = true;
            play_menu_close();
            story_phone_set(true), story.app = 8;
            break;
        case 20:
            if (begin_save_job()) {
                finish_save_job();
                s_play_again = -2, glfwSetWindowShouldClose(window, GLFW_TRUE);
            } else {
                page(0);
                story_note(i18n::tr_lit("El mapa no se pudo guardar: seguís acá, no se perdió nada."), 2);
            }
            break;
        case 21: s_play_again = -2, glfwSetWindowShouldClose(window, GLFW_TRUE); break;
        default: break;
        }
    };

    std::future<std::filesystem::path> play_photo_done;
    auto play_frame = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& io = ImGui::GetIO();
        const double now = glfwGetTime();
        if (cfg.beamng) return;
        // a photo (the phone's camera, or F12): the interface goes away for it, then the picture, then it is back
        if (play_shared.on && !play_shared.photo && !io.WantTextInput && !ui::ui_auto_active() && ImGui::IsKeyPressed(ImGuiKey_F12, false)) play_shared.photo = 6;
        if (play_photo_done.valid() && play_photo_done.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            const auto p = play_photo_done.get();
            story_note(p.empty() ? std::string(i18n::tr_lit("La foto no se pudo guardar.")) : std::string(i18n::tr_lit("Foto guardada en Imágenes")) + " \\ Feditor \\ " + omsi::path_utf8(p.filename()), p.empty() ? 2 : 1);
        }
        if (play_shared.photo > 0) {
            if (const int at = --play_shared.photo; at == 3 && !play_photo_done.valid())
                if (const auto dir = omsi::app::photo_folder(); !dir.empty()) {
                    SYSTEMTIME t{};
                    GetLocalTime(&t);
                    char name[64];
                    std::snprintf(name, sizeof(name), "%04d-%02d-%02d %02d-%02d-%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
                    const auto bmp = dir / (std::string(name) + ".bmp"), jpg = dir / (std::string(name) + ".jpg");
                    renderer.set_pending_screenshot(bmp);
                    play_photo_done = std::async(std::launch::async, [bmp, jpg] { return omsi::app::photo_to_jpg(bmp, jpg) ? jpg : std::filesystem::path(); });
                    log::info("play: a photo");
                }
            return;
        }
        if (const int go = std::exchange(play_wants, -1); go == 4) play_leave();
        else if (go >= 0) play_enter(go);
        // (test: FEDITOR_PLAY=<0..3>, that way of playing 8 s after the map is there)
        static const char* s_test = std::getenv("FEDITOR_PLAY");
        if (s_test && !play_shared.on && !stream_busy() && boot_hidden_frames <= 0 && now > 8.0) {
            if (!story.loaded) story_load();
            play.with_story = story.on;
            play_enter(std::atoi(s_test));
            s_test = nullptr;
        }
        if (play_resume >= 0 && !stream_busy() && boot_hidden_frames <= 0 && !panel.imgui_state().busy_overlay) { // (another map, chosen while playing)
            if (!story.loaded) story_load();
            play.with_story = story.on;
            play_enter(play_resume);
            play_resume = -1;
        }
        // «Conducir» is the story, on foot where it was said (the other ways: «Modos» in the phone)
        if ((play_resume == -3 || (play.begin && now - play.since > 0.4)) && !play_shared.on && !stream_busy() && boot_hidden_frames <= 0 && !panel.imgui_state().busy_overlay) {
            if (!story.loaded) story_load();
            play.with_story = true, play.begin = false;
            play_enter(0);
            if (play_resume == -3) play_resume = -1;
        }
        if (ui::take_play_request() && !play_shared.on) {
            const char* why = save_job_active          ? i18n::tr_lit("Esperá a que termine de guardar.")
                              : sco_path_edit.active   ? i18n::tr_lit("Primero cerrá la edición de caminos del objeto.")
                              : stream_busy()          ? i18n::tr_lit("El mapa todavía se está cargando.")
                                                       : nullptr;
            if (why) panel.set_status(why);
            else {
                if (!story.loaded) story_load();
                play.with_story = true, play_spots.here = true;
                play_spots_fill(cfg.global.entrypoints, omsi::path_utf8(cfg.global.root.filename()));
            }
        }
        if (play_spots.open) play_draw_spots();
        if (play.choosing) play_draw_choose();
        play_shared.get = play_shared.on && !play_shared.riding && !play_shared.near_use && !play_shared.menu && !story.phone && !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt &&
                          (glfwGetKey(window, GLFW_KEY_ENTER) == GLFW_PRESS || (coop_walk_active && !bus_drive_active && glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS));
        if (play_shared.on && !play_shared.menu) play_draw_keys();
        if (play_shared.on) {
            if (s_play_again > -2) s_play_again = play_shared.mode;
            if (play_shared.menu) {
                if (!sim_paused && !play_online()) set_sim_paused(true); // (coming back from another program lets it go)
                play_draw_menu();
            } else if (!bus_drive_active && !coop_walk_active && !pending_bus_spawn && !phone_trip.at) {
                // neither at the wheel nor on foot: Shift+F7 asked for the editor, or the vehicle is gone
                if (drive_resume.valid) {
                    const auto keep = drive_resume;
                    play_leave();
                    drive_resume = keep;
                    set_sim_paused(true);
                } else if (play.lost < 0.0) play.lost = now;
                else if (now - play.lost > 0.3) play.lost = -1.0, coop_walk_enter();
            } else {
                play.lost = -1.0;
            }
            // (the keys that matter are in the corner: play_draw_keys)
            if (const double age = now - play.since; play_shared.on && !play_shared.menu && !story.phone && !play.keys && age < 14.0) {
                const float k = static_cast<float>((std::min)(1.0, (std::min)(age * 2.0, 14.0 - age)));
                const ImGuiViewport* vp = ImGui::GetMainViewport();
                const char* t = bus_drive_active ? i18n::tr_lit("Tab celular  ·  Enter bajar  ·  Esc menú") : i18n::tr_lit("Tab celular  ·  E subir al vehículo de al lado  ·  Alt cursor  ·  Esc menú");
                const ImVec2 ts = ImGui::CalcTextSize(t), p(vp->Pos.x + (vp->Size.x - ts.x) * 0.5f, vp->Pos.y + vp->Size.y - ts.y - 34.f);
                ImDrawList* dl = ImGui::GetBackgroundDrawList();
                dl->AddRectFilled(ImVec2(p.x - 14.f, p.y - 7.f), ImVec2(p.x + ts.x + 14.f, p.y + ts.y + 7.f), IM_COL32(16, 18, 24, static_cast<int>(200.f * k)), 10.f);
                dl->AddText(p, IM_COL32(236, 239, 245, static_cast<int>(255.f * k)), t);
            }
        }
        // the pad goes over the interface only while there is something of the game's to choose in it
        const bool pad = play.choosing || play_spots.open || play_shared.menu || play_shared.phone_keys;
        if (pad != play.gamepad) {
            play.gamepad = pad;
            if (pad) io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
            else io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
        }
    };
