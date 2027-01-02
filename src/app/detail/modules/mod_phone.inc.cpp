    // ===== The phone (Ctrl+T, the pad's Back) and the cards of the places ============================================
    // (inside mod_story). The whole game is chosen in it: the way, the work, the lines, the vehicles, the map, the quick
    // settings (Feditor 1.48: a phone of today, with its home screen, its apps, light and dark, and its own soft sounds from
    // tools/phone_sounds). It works with the story and, playing (mod_play_mode), without it. Its settings are the player's,
    // not the game's: feditor_celular.txt.
    struct PhoneUi {
        float open = 0.f;     // 0 put away .. 1 out
        float k = 0.f;        // the app: 0 its icon .. 1 the whole screen
        int shown = 0;        // the app on the screen (story.app: the one asked for)
        ImVec2 from;          // the middle of its icon
        double real = 0.0;
        bool loaded = false, focus = false;
        int theme = 0;        // 0 by the hour, 1 light, 2 dark
        int wall = 0, volume = 60;
        bool keys = true, notices = true;
        ImGuiID active = 0;
        int seg[16] = {};     // the segment of each app
        int step = 0;         // choosing a line: 0 the line, 1 the way, 2 the time, 3 the bus
        std::string bus;      // ... the one for it (empty: the one being driven)
        char find[64] = {};
        std::future<std::vector<omsi::map::MapSummary>> maps_scan;
        std::vector<omsi::map::MapSummary> maps;
        bool maps_asked = false;
    } phone_ui;
    const auto phone_file = [&]() { return story_path().parent_path() / "feditor_celular.txt"; };
    auto phone_load = [&]() {
        auto& u = phone_ui;
        u.loaded = true;
        std::ifstream f(phone_file());
        for (std::string l; std::getline(f, l);) {
            const auto eq = l.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = l.substr(0, eq);
            const int v = std::atoi(l.c_str() + eq + 1);
            if (k == "tema") u.theme = (std::clamp)(v, 0, 2);
            else if (k == "fondo") u.wall = (std::clamp)(v, 0, 5);
            else if (k == "volumen") u.volume = (std::clamp)(v, 0, 100);
            else if (k == "teclas") u.keys = v != 0;
            else if (k == "avisos") u.notices = v != 0;
            else if (k == "persona") player_body.human = v;
        }
    };
    auto phone_save = [&]() {
        const auto& u = phone_ui;
        std::ofstream f(phone_file(), std::ios::trunc);
        f << "tema=" << u.theme << "\nfondo=" << u.wall << "\nvolumen=" << u.volume << "\nteclas=" << (u.keys ? 1 : 0) << "\navisos=" << (u.notices ? 1 : 0) << "\npersona=" << player_body.human << "\n";
    };
    auto phone_sound = [&](omsi::editor::SfxCue cue, float pitch = 1.f) {
        if (phone_ui.volume > 0 && !sim_paused) editor_sfx.play_own(cue, static_cast<float>(phone_ui.volume) * 0.01f, pitch);
    };
    story_sound = [&](omsi::editor::SfxCue cue) {
        if (!play_shared.on && !story.on) return;
        if (cue != omsi::editor::SfxCue::PhoneNotice || phone_ui.notices) phone_sound(cue);
    };
    // (mod_play_mode sets them)
    std::function<void(int)> play_go = [](int) {};
    std::function<void()> play_to_editor = [] {};
    // Into the vehicle of the player's, as with F7 beside it
    auto phone_get_in = [&]() {
        if (!omsi_bus || bus_drive_active) return;
        coop_walk_exit();
        drive_resume.valid = false;
        bus_drive_active = true;
        camera.editor_nav = false;
        bus_cam_mode = 1;
        bus_cam_driver_idx = (std::max)(0, omsi_bus->doc.std_driver_camera_index);
        bus_cam_need_snap = true;
        apply_bus_camera(*omsi_bus);
    };
    // A trip chosen in the phone: its bus, the player into it, then the trip from its first stop
    struct PhoneTrip {
        int at = 0; // 1 the bus is asked for, 2 it is loading
        omsi::duty::Choice pick;
        std::string file;
        double t = 0.0;
    } phone_trip;
    auto phone_trip_tick = [&](double now) {
        auto& t = phone_trip;
        if (!t.at) return;
        if (!t.file.empty()) {
            if (pending_bus_spawn) {
                t.at = 2, t.t = now;
                return;
            }
            if (t.at == 1 && now - t.t < 3.0) return;
            if (!omsi_bus || !story_same(story_rel(omsi_bus->bus_file), t.file)) {
                if (now - t.t > 6.0) t.at = 0, story_note(omsi::ui::i18n::tr_lit("El colectivo no se pudo cargar. Elegí otro."), 2);
                return;
            }
        }
        if (!omsi_bus) {
            t.at = 0;
            return;
        }
        if (!bus_drive_active) phone_get_in();
        t.at = 0;
        const bool was_first = duty_ui.at_first, was_clock = duty_ui.set_clock;
        duty_ui.at_first = duty_ui.set_clock = true;
        if (duty_begin(t.pick)) omsi::duty::panel_open() = false;
        else story_note(omsi::ui::i18n::tr_lit("Ese viaje no se pudo empezar."), 2);
        duty_ui.at_first = was_first, duty_ui.set_clock = was_clock;
    };
    auto phone_trip_start = [&](const omsi::duty::Choice& pick, const std::string& bus, double now) {
        story_shared.goal = false, story.nav = false;
        phone_trip.pick = pick, phone_trip.file.clear(), phone_trip.at = 1, phone_trip.t = now;
        if (bus.empty()) return;
        if (omsi::duty::current().active) omsi::duty::stop(); // (else the new bus would go on with the trip before)
        phone_trip.file = bus;
        float x = camera.target_x, y = camera.target_y, p[4];
        if (coop_walk_active) x = walk.x, y = walk.y;
        else if (omsi_bus) x = omsi_bus->x, y = omsi_bus->y;
        if (story_place(x, y, 0.f, 400.f, true, p)) bus_spawn_at = std::array<float, 3>{p[0], p[1], p[3]};
        bus_spawn_keep_next = omsi_bus != nullptr;
        request_spawn_omsi_bus(story_u8(cfg.omsi_root / std::filesystem::u8path(bus)));
    };

    auto story_phone_set = [&](bool on) {
        auto& s = story;
        if (s.phone == on) return;
        s.phone = on;
        s.lines_t = (std::min)(s.lines_t, story_now() - 290.0);
        phone_sound(omsi::editor::SfxCue::PhoneLock, on ? 1.f : 0.9f);
        if (on) phone_ui.focus = true;
        else ImGui::SetWindowFocus(nullptr);
        // (on foot the mouse turns the view: lent to the phone while it is open)
        if (coop_walk_active && (on ? !coop_walk_cursor : s.phone_cursor && coop_walk_cursor)) {
            coop_walk_cursor = on;
            glfwSetInputMode(window, GLFW_CURSOR, on ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_DISABLED);
            walk.have_mouse = false;
            s.phone_cursor = on;
        }
    };
    story_phone_ask = [&](int app) { story_phone_set(true), story.app = app; };
    const auto story_dist = [](double m) {
        char b[32];
        if (m < 950.0) std::snprintf(b, sizeof(b), "%.0f m", std::round(m / 10.0) * 10.0);
        else std::snprintf(b, sizeof(b), "%.1f km", m / 1000.0);
        return std::string(b);
    };
    auto story_where = [&](float& x, float& y) {
        x = camera.target_x, y = camera.target_y;
        if (coop_walk_active) x = walk.x, y = walk.y;
        else if (bus_drive_active && omsi_bus) x = omsi_bus->x, y = omsi_bus->y;
    };
    auto story_go_to = [&](const StoryPlace& p, const std::string& name) {
        if (story.job != StoryJob::None || story.line_at == 1) return story_note(omsi::ui::i18n::tr_lit("Primero terminá el trabajo que tenés."), 2);
        story_goal(p.x, p.y, p.z, name);
        story.nav = true;
    };
    // The vehicle being driven into the garage
    auto story_garage_in = [&](int home) {
        auto& s = story;
        const std::string rel = story_rel(omsi_bus->bus_file);
        StoryVeh* q = story_state(rel);
        if (!q || q == &s.line.state) return;
        q->home = home, q->x = s.homes[static_cast<std::size_t>(home)].x, q->y = s.homes[static_cast<std::size_t>(home)].y;
        const auto& b = *omsi_bus;
        const float h = b.heading_deg / 57.29578f, side = b.doc.bbox_half_x + 0.9f, wx = b.x + std::cos(h) * side, wy = b.y - std::sin(h) * side, wz = b.z;
        exit_bus_drive();
        despawn_omsi_bus();
        coop_walk_enter();
        if (coop_walk_active) walk.x = wx, walk.y = wy, walk.z = coop_ground(wx, wy, wz + 3.f), coop_walk_edit = false, walk_from_vehicle = true;
        story_note(omsi::ui::i18n::tr_lit("Guardado en el garaje."), 1);
        s.dirty = true;
        story_save();
    };
    const auto story_stands_here = [&](const std::string& rel) { // on the map already
        if (omsi_bus && story_same(story_rel(omsi_bus->bus_file), rel)) return true;
        return std::any_of(parked_buses.begin(), parked_buses.end(), [&](const auto& b) { return story_same(story_rel(b->bus_file), rel); });
    };
    // At home, at the service station: what can be done there; their names over the street
    auto story_draw_places = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        const bool driving = bus_drive_active && omsi_bus && omsi_bus->oo;
        if (!s.on || cfg.beamng || (!driving && !coop_walk_active)) return;
        float x, y;
        story_where(x, y);
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        if (now - s.place_t < 3.0) { // (asleep)
            const float k = static_cast<float>((std::min)(1.0, (std::min)((now - s.place_t) * 3.0 + 0.4, (3.0 - (now - s.place_t)) * 0.9)));
            ImGui::GetForegroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(0, 0, 0, static_cast<int>(250.f * k)));
        } else if (s.sleep < 8.f) { // (the eyes close)
            const float k = (std::max)(0.f, static_cast<float>(std::sin(now * 1.1)) - 0.55f) * 1.7f;
            ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(0, 0, 0, static_cast<int>(200.f * (std::min)(k, 1.f))));
        }
        {
            float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{};
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            camera.build_world_view_proj(fh > 0.f ? fw / fh : 1.6f, wvp);
            const ImGuiIO& io = ImGui::GetIO();
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            const auto sign = [&](const StoryPlace& p, const char* name, ImU32 col) {
                const float px = static_cast<float>(p.x - tile_ox), py = static_cast<float>(p.y - tile_oy), d = std::hypot(px - x, py - y);
                float sx = 0.f, sy = 0.f;
                if (p.map != s.map || d > 160.f || !world_to_screen(px, py, p.z + 2.6f, 0.f, 0.f, fw, fh, wvp, sx, sy)) return;
                const ImVec2 at(vp->Pos.x + sx * io.DisplaySize.x / (std::max)(fw, 1.f), vp->Pos.y + sy * io.DisplaySize.y / (std::max)(fh, 1.f)), ts = ImGui::CalcTextSize(name);
                dl->AddRectFilled(ImVec2(at.x - ts.x * 0.5f - 8.f, at.y - ts.y - 6.f), ImVec2(at.x + ts.x * 0.5f + 8.f, at.y + 4.f), col, 6.f);
                dl->AddTriangleFilled(ImVec2(at.x - 6.f, at.y + 4.f), ImVec2(at.x + 6.f, at.y + 4.f), ImVec2(at.x, at.y + 12.f), col);
                dl->AddText(ImVec2(at.x - ts.x * 0.5f, at.y - ts.y - 1.f), IM_COL32(255, 255, 255, 255), name);
            };
            for (const auto& p : s.homes)
                if (p.mine) sign(p, i18n::tr_lit("Mi casa"), IM_COL32(44, 110, 190, 225));
            for (const auto& p : s.pumps) sign(p, i18n::tr_lit("Estación de servicio"), IM_COL32(190, 90, 30, 225));
        }
        const bool stands = !driving || std::fabs(s.v_was) < 0.9f;
        if (!stands || s.job == StoryJob::Offer || (s.job != StoryJob::None && s.job != StoryJob::Deliver && s.job != StoryJob::Pickup)) return;
        StoryPlace* home = story_near_place(s.homes, x, y, driving ? 16.f : 9.f, true);
        StoryPlace* pump = home ? nullptr : story_near_place(s.pumps, x, y, driving ? 16.f : 9.f, false);
        if (!home && !pump) return;
        if (home && !driving && (houses.at || houses.inside == story_home_index(home))) return; // (its own door, bed and kitchen instead)
        StoryVeh* q = driving ? story_state(story_rel(omsi_bus->bus_file)) : nullptr;
        const bool lent = q == &s.line.state;
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.72f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(340.f, 0.f), ImVec2(440.f, 600.f));
        std::string out;
        int act = 0;
        if (ImGui::Begin("##story_place", nullptr, kStoryCard)) {
            const auto button = [&](const char* name, int k, bool ok) {
                ImGui::BeginDisabled(!ok);
                if (ImGui::Button(name, ImVec2(-1.f, 0.f))) act = k;
                ImGui::EndDisabled();
            };
            char b[200];
            if (home) {
                const int hi = story_home_index(home), in = story_garage_count(hi);
                ImGui::Text("%s  (%s)", i18n::tr_lit("Mi casa"), story_home_name(home->tier));
                if (coop_walk_active && !coop_walk_cursor) ImGui::TextDisabled("%s", i18n::tr_lit("Con Alt aparece el cursor para usar los botones."));
                button(i18n::tr_lit("Dormir ocho horas"), 1, !driving && s.sleep < 90.f);
                std::snprintf(b, sizeof(b), "%s  %s", i18n::tr_lit("Cocinar y comer"), story_money(5).c_str());
                button(b, 2, !driving && s.hunger < 85.f && s.money >= 5.0);
                if (q && !lent) {
                    if (story_burns(q->file) == 2) button(i18n::tr_lit("Cargar la batería"), 3, q->fuel < 0.97f);
                    std::snprintf(b, sizeof(b), "%s  (%d/2)", i18n::tr_lit("Guardar en el garaje"), in);
                    button(b, 4, in < 2 && s.job == StoryJob::None);
                } else if (!driving) {
                    for (const auto& v : s.vehs) {
                        if (v.home != hi) continue;
                        const auto* c = story_car(v.file);
                        std::snprintf(b, sizeof(b), "%s: %s", i18n::tr_lit("Sacar del garaje"), c ? c->name.c_str() : v.file.c_str());
                        ImGui::PushID(v.file.c_str());
                        ImGui::BeginDisabled(static_cast<bool>(pending_bus_spawn));
                        if (ImGui::Button(b, ImVec2(-1.f, 0.f))) out = v.file;
                        ImGui::EndDisabled();
                        ImGui::PopID();
                    }
                    ImGui::TextDisabled("%s  %d/2", i18n::tr_lit("Garaje:"), in);
                }
                button(i18n::tr_lit("Guardar la partida"), 5, true);
            } else {
                ImGui::TextUnformatted(i18n::tr_lit("Estación de servicio"));
                if (!q) ImGui::TextDisabled("%s", i18n::tr_lit("Vení con tu vehículo para cargar, inflar las ruedas o arreglarlo."));
                else {
                    const auto* c = story_car(q->file);
                    const double fill = std::ceil((1.0 - q->fuel) * story_fill(c ? c->kind : 2)), mend = story_mend_cost(*q);
                    ImGui::TextWrapped("%s", story_troubles(*q).c_str());
                    if (const int burns = story_burns(q->file); burns && !lent) {
                        std::snprintf(b, sizeof(b), "%s  %s", burns == 2 ? i18n::tr_lit("Cargar la batería") : i18n::tr_lit("Llenar el tanque"), story_money(fill).c_str());
                        button(b, 11, q->fuel < 0.98f && s.money >= 1.0);
                    }
                    button(i18n::tr_lit("Inflar las ruedas"), 12, q->soft > 0.01f);
                    std::snprintf(b, sizeof(b), "%s  %s", i18n::tr_lit("Lavar"), story_money(lent ? 0 : 6).c_str());
                    button(b, 13, q->dirt > 0.05f && (lent || s.money >= 6.0));
                    if (!lent) {
                        std::snprintf(b, sizeof(b), "%s  %s", i18n::tr_lit("Taller: motor, frenos y caja"), story_money(mend).c_str());
                        button(b, 14, mend >= 1.0 && s.money >= mend);
                    }
                }
            }
        }
        ImGui::End();
        switch (act) {
        case 1: story_sleep(*home); break;
        case 2: s.money -= 5.0, s.hunger = (std::min)(100.f, s.hunger + 45.f + 12.f * static_cast<float>(home->tier)), s.energy = 100.f, s.dirty = true; break;
        case 3: q->fuel = 1.f, s.dirty = true, story_note(i18n::tr_lit("Batería cargada."), 1); break;
        case 4: story_garage_in(story_home_index(home)); break;
        case 5:
            if (s.slot.empty()) s.app = 8, story_phone_set(true);
            else story_save_slot(s.slot);
            break;
        case 11: { // (as much as the money is enough for)
            const auto* c = story_car(q->file);
            const double full = story_fill(c ? c->kind : 2), pay = (std::min)(s.money, std::ceil((1.0 - q->fuel) * full));
            q->fuel = story_part(q->fuel + static_cast<float>((pay + 0.99) / full)), s.money -= pay, s.dirty = true;
            break;
        }
        case 12: q->soft = 0.f, s.dirty = true; break;
        case 13: q->dirt = 0.f, s.money -= lent ? 0.0 : 6.0, s.dirty = true; break;
        case 14: s.money -= story_mend_cost(*q), q->engine = q->brakes = 1.f, q->gears = 0.f, s.dirty = true; break;
        default: break;
        }
        if (!out.empty())
            if (auto* v = story_state(out)) v->home = -1, story_bring(out);
    };

    auto story_phone = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        using Cue = omsi::editor::SfxCue;
        auto& s = story;
        auto& u = phone_ui;
        const bool driving = bus_drive_active && omsi_bus && omsi_bus->oo;
        const auto& io = ImGui::GetIO();
        story_shared.phone_x = 0.f;
        play_shared.phone_keys = play_shared.phone_over = false;
        phone_trip_tick(now);
        const bool usable = (s.on || play_shared.on) && !cfg.beamng && (driving || coop_walk_active);
        const double real = glfwGetTime();
        const float dt = static_cast<float>((std::clamp)(real - u.real, 0.0, 0.05));
        u.real = real;
        if (!usable) {
            s.phone = false, u.open = 0.f;
            return;
        }
        if (!u.loaded) phone_load();
        if (play_shared.menu) return; // (Escape's menu is up: the phone waits as it is)
        if (!io.WantTextInput && ((io.KeyCtrl && !io.KeyShift && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_T, false)) || (play_shared.on && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) || (play_shared.on && ImGui::IsKeyPressed(ImGuiKey_GamepadBack, false)))) story_phone_set(!s.phone);
        // (test: FEDITOR_PHONE=<app>[+], the phone open there; with +, the next one every 4 s)
        static const char* s_test = std::getenv("FEDITOR_PHONE");
        if (s_test) {
            static const double s_t0 = now;
            if (now - s_t0 > 6.0) story_phone_set(true), s.app = std::strchr(s_test, '+') ? static_cast<int>((now - s_t0 - 6.0) / 4.0) % 15 : std::atoi(s_test);
        }
        // (test: FEDITOR_STORY_TOUR=<step>[+], on foot: 1 buys the first home and goes there, 2 sleeps, 3 the service
        // station, 4 takes the first line and goes to its stop; with +, one after the other every 8 s)
        if (static const char* s_tour = std::getenv("FEDITOR_STORY_TOUR"); s_tour && coop_walk_active) {
            static const double s_t0 = now;
            static int s_step = 0;
            const int step = std::strchr(s_tour, '+') ? (std::min)(4, static_cast<int>((now - s_t0) / 8.0)) : now - s_t0 > 8.0 ? std::atoi(s_tour) : 0;
            const auto go = [&](double wx, double wy, float wz) { walk.x = static_cast<float>(wx - tile_ox), walk.y = static_cast<float>(wy - tile_oy), walk.z = coop_ground(walk.x, walk.y, wz + 2.5f); };
            if (step != s_step) {
                bool done = false;
                if (step == 1 && !s.homes.empty()) s.homes[0].mine = done = true, go(s.homes[0].x, s.homes[0].y, s.homes[0].z);
                else if (step == 2 && !s.homes.empty()) s.sleep = 20.f, s.shift_trips = 1, s.shift_stars = 5.0, story_sleep(s.homes[0]), done = true;
                else if (step == 3 && !s.pumps.empty()) go(s.pumps[0].x, s.pumps[0].y, s.pumps[0].z), done = true;
                else if (step == 4) {
                    if (s.lines.empty() && !s.scan.valid() && now - s.lines_t > 3.0) story_find_lines(now);
                    if (!s.lines.empty()) {
                        if (s.job != StoryJob::None) story_drop_job(false);
                        const StoryLine l = s.lines.front();
                        story_line_take(l, false, now);
                        s.line_moved = done = true;
                        go(l.x + 2.0, l.y, l.z);
                    }
                }
                if (done) s_step = step, log::info("story: tour " + std::to_string(step));
            }
            static int s_at = -1;
            if (s_at != s.line_at) s_at = s.line_at, log::info("story: line state " + std::to_string(s_at));
        }
        u.open = (std::clamp)(u.open + (s.phone ? dt : -dt) / 0.26f, 0.f, 1.f);
        if (u.open <= 0.f) return;
        // which apps there are: those the way of playing uses
        const int mode = play_shared.on && !(s.on && play_shared.mode == 0) ? play_shared.mode : -1; // (the story on foot has them all)
        const auto has = [&](int a) {
            switch (a) {
            case 0: case 7: case 11: case 12: return true;
            case 1: return s.on && (mode < 0 || mode == 2);
            case 2: return mode == 3 || (s.on && (mode < 0 || mode == 2));
            case 3: return mode < 0 || mode == 1 || mode == 2;
            case 4: case 5: case 8: case 9: return s.on;
            case 6: return true;
            case 13: case 16: return play_shared.on;
            case 20: return online_unread() >= 0; // (mod_online_phone)
            case 15: return tow.at || (own_cars.there.load() && (s.on ? mode < 0 || mode == 2 : mode == 0 || mode == 1));
            case 14: return refuse.at || (own_cars.there.load() && (s.on ? mode < 0 || mode == 2 : mode == 0 || mode == 1)); // (without the story: for the fun of it)
            default: return false;
            }
        };
        if (!has(s.app)) s.app = 0;
        const auto name_of = [&](int a) -> const char* {
            switch (a) {
            case 1: return i18n::tr_lit("Pedidos");
            case 2: return i18n::tr_lit("Colectivos");
            case 3: return i18n::tr_lit("Vehículos");
            case 4: return i18n::tr_lit("Casas");
            case 5: return i18n::tr_lit("Comida");
            case 6: return i18n::tr_lit("Viajes");
            case 7: return i18n::tr_lit("Mapas");
            case 8: return i18n::tr_lit("Partidas");
            case 9: return i18n::tr_lit("Perfil");
            case 11: return i18n::tr_lit("Ajustes");
            case 12: return i18n::tr_lit("Avisos");
            case 13: return i18n::tr_lit("Modos");
            case 14: return i18n::tr_lit("Recolección");
            case 15: return i18n::tr_lit("Grúa");
            case 16: return i18n::tr_lit("Cámara");
            case 20: return i18n::tr_lit("Mensajes");
            default: return "";
            }
        };
        // from one app to another: the old one goes back into its icon, the new one comes out of its own
        const bool same = u.shown == s.app;
        if (!same && u.k <= 0.f) {
            u.shown = s.app, u.find[0] = 0;
            if (s.app) phone_sound(Cue::PhoneSlide);
        } else if (!same && u.k >= 1.f) phone_sound(Cue::PhoneSlide, 0.9f);
        u.k = (std::clamp)(u.k + (same && u.shown ? dt : -dt) / 0.2f, 0.f, 1.f);
        const auto ease = [](float t) { return t * t * (3.f - 2.f * t); };

        float x, y;
        story_where(x, y);
        const auto dist_to = [&](double wx, double wy) { return std::hypot(wx - tile_ox - x, wy - tile_oy - y); };
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float fs = ImGui::GetFontSize(), h = (std::min)(fs * 42.f, vp->Size.y * 0.9f), w = (std::min)(fs * 21.f, h * 0.56f), edge = fs * 0.5f;
        const float slide = (1.f - ease(u.open)) * (h + 40.f);
        const ImVec2 at(vp->Pos.x + vp->Size.x - w - 24.f, vp->Pos.y + vp->Size.y - h - 24.f + slide);
        story_shared.phone_x = at.x;
        const bool slow = !driving || std::fabs(s.v_was) < 1.5f, stands = !driving || [&] {
            OoStatus st{};
            oo_status(omsi_bus->oo, &st);
            return std::fabs(st.speed_kmh) < 3.f;
        }();
        // standing, the arrows and the pad go over the phone; on the move they stay the vehicle's and the phone is the mouse's
        const bool keys = s.phone && stands && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        play_shared.phone_keys = s.phone && stands;
        const ImGuiWindowFlags nav = play_shared.phone_keys ? ImGuiWindowFlags_None : ImGuiWindowFlags_NoNavInputs;

        // --- its colours
        const int hour = static_cast<int>(story_hour()) % 24, minute = static_cast<int>(story_hour() * 60.0) % 60;
        const bool dark = u.theme == 2 || (u.theme == 0 && (hour >= 20 || hour < 7));
        const ImU32 bg = dark ? IM_COL32(15, 16, 20, 255) : IM_COL32(240, 241, 246, 255), card = dark ? IM_COL32(33, 35, 42, 255) : IM_COL32(255, 255, 255, 255), ink = dark ? IM_COL32(241, 243, 248, 255) : IM_COL32(20, 22, 28, 255),
                    faint = dark ? IM_COL32(152, 158, 172, 255) : IM_COL32(104, 110, 124, 255), line = dark ? IM_COL32(56, 60, 70, 255) : IM_COL32(220, 222, 230, 255), accent = dark ? IM_COL32(70, 138, 255, 255) : IM_COL32(26, 108, 238, 255),
                    good = dark ? IM_COL32(92, 210, 130, 255) : IM_COL32(20, 138, 68, 255), bad = dark ? IM_COL32(255, 122, 108, 255) : IM_COL32(204, 46, 40, 255), soft = dark ? IM_COL32(50, 53, 63, 255) : IM_COL32(228, 230, 237, 255), warn = dark ? IM_COL32(250, 200, 92, 255) : IM_COL32(170, 104, 0, 255);
        const ImU32 white = IM_COL32(255, 255, 255, 255);
        const std::pair<ImGuiCol, ImU32> cols[] = {{ImGuiCol_Text, ink}, {ImGuiCol_TextDisabled, faint}, {ImGuiCol_WindowBg, 0}, {ImGuiCol_ChildBg, 0}, {ImGuiCol_Border, line}, {ImGuiCol_Button, soft},
                                                   {ImGuiCol_ButtonHovered, line}, {ImGuiCol_ButtonActive, line}, {ImGuiCol_FrameBg, soft}, {ImGuiCol_FrameBgHovered, soft}, {ImGuiCol_FrameBgActive, soft},
                                                   {ImGuiCol_SliderGrab, accent}, {ImGuiCol_SliderGrabActive, accent}, {ImGuiCol_CheckMark, accent}, {ImGuiCol_PlotHistogram, accent}, {ImGuiCol_Separator, line},
                                                   {ImGuiCol_ScrollbarBg, 0}, {ImGuiCol_ScrollbarGrab, line}, {ImGuiCol_ScrollbarGrabHovered, faint}, {ImGuiCol_ScrollbarGrabActive, faint}, {ImGuiCol_NavCursor, accent}, {ImGuiCol_PopupBg, card}};
        for (const auto& [c, v] : cols) ImGui::PushStyleColor(c, v);
        const std::pair<ImGuiStyleVar, float> nums[] = {{ImGuiStyleVar_WindowRounding, 0.f}, {ImGuiStyleVar_WindowBorderSize, 0.f}, {ImGuiStyleVar_ChildRounding, fs * 0.8f}, {ImGuiStyleVar_ChildBorderSize, 0.f}, {ImGuiStyleVar_FrameRounding, fs * 0.65f},
                                                       {ImGuiStyleVar_FrameBorderSize, 0.f}, {ImGuiStyleVar_GrabRounding, fs * 0.6f}, {ImGuiStyleVar_ScrollbarSize, fs * 0.4f}, {ImGuiStyleVar_ScrollbarRounding, fs * 0.2f}};
        for (const auto& [c, v] : nums) ImGui::PushStyleVar(c, v);
        const std::pair<ImGuiStyleVar, ImVec2> pairs[] = {{ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f)}, {ImGuiStyleVar_FramePadding, ImVec2(fs * 0.7f, fs * 0.42f)}, {ImGuiStyleVar_ItemSpacing, ImVec2(fs * 0.5f, fs * 0.5f)}};
        for (const auto& [c, v] : pairs) ImGui::PushStyleVar(c, v);
        ImGui::SetNextWindowPos(at, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        if (std::exchange(u.focus, false)) ImGui::SetNextWindowFocus();
        const bool shown = ImGui::Begin("##story_phone", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | nav);
        const auto finish = [&] {
            ImGui::End();
            ImGui::PopStyleVar(static_cast<int>(std::size(nums) + std::size(pairs)));
            ImGui::PopStyleColor(static_cast<int>(std::size(cols)));
        };
        if (!shown) return finish();
        ImGuiWindow* const me = ImGui::GetCurrentWindow();
        play_shared.phone_over = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        if (u.keys && io.WantTextInput && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && (io.InputQueueCharacters.Size > 0 || ImGui::IsKeyPressed(ImGuiKey_Backspace)))
            phone_sound(Cue::PhoneKey, static_cast<float>(story_random(0.94, 1.06)));
        char b[256];
        ImFont* const plain = ImGui::GetFont();
        ImFont* const strong = ui::ui_font_strong() ? ui::ui_font_strong() : plain;
        const auto grad = [](ImDrawList* dl, ImVec2 a, ImVec2 c, ImU32 top, ImU32 low, float r) {
            const int v0 = dl->VtxBuffer.Size;
            dl->AddRectFilled(a, c, IM_COL32_WHITE, r);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a, ImVec2(a.x, c.y), top, low);
        };
        const auto fade = [](ImU32 c, float k) { return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(static_cast<float>(c >> IM_COL32_A_SHIFT) * k) << IM_COL32_A_SHIFT); };
        // (one line of text, cut where the room ends; align 0 left, 0.5 middle, 1 right)
        const auto put = [&](ImDrawList* dl, ImFont* f, float size, ImVec2 p, float most, ImU32 col, const std::string& said, float align = 0.f) {
            const std::string t = omsi::text::on_screen(said); // (right to left where it is read so)
            const ImVec2 ts = f->CalcTextSizeA(size, FLT_MAX, 0.f, t.c_str());
            if (align > 0.f) p.x += (std::max)(0.f, most - ts.x) * align;
            const ImVec4 clip(p.x, p.y - 2.f, p.x + most, p.y + size * 1.6f);
            dl->AddText(f, size, p, fade(col, ImGui::GetStyle().Alpha), t.c_str(), nullptr, 0.f, ts.x > most ? &clip : nullptr);
        };
        // something to press with nothing of its own to see (a Button: the arrows and the pad reach it)
        const auto hit = [&](const char* id, ImVec2 p, ImVec2 size, float round) {
            ImGui::SetCursorScreenPos(p);
            ImGui::PushStyleColor(ImGuiCol_Button, 0);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(128, 132, 144, 40));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(128, 132, 144, 80));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, round);
            const bool on = ImGui::Button(id, size);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(3);
            return on;
        };

        // --- its body: metal, glass, the screen
        ImDrawList* const dl = ImGui::GetWindowDrawList();
        const float round = fs * 2.5f;
        const ImVec2 sa(at.x + edge, at.y + edge), sb(at.x + w - edge, at.y + h - edge);
        const float sw = sb.x - sa.x, sh = sb.y - sa.y, in_round = round - edge;
        grad(dl, at, ImVec2(at.x + w, at.y + h), IM_COL32(96, 100, 110, 255), IM_COL32(44, 46, 52, 255), round);
        dl->AddRectFilled(ImVec2(at.x + 2.f, at.y + 2.f), ImVec2(at.x + w - 2.f, at.y + h - 2.f), IM_COL32(6, 6, 8, 255), round - 2.f);
        static constexpr ImU32 kWalls[6][2] = {{IM_COL32(58, 84, 190, 255), IM_COL32(196, 112, 168, 255)}, {IM_COL32(18, 110, 130, 255), IM_COL32(92, 190, 150, 255)}, {IM_COL32(238, 150, 84, 255), IM_COL32(150, 62, 110, 255)},
                                               {IM_COL32(40, 44, 56, 255), IM_COL32(94, 102, 122, 255)}, {IM_COL32(112, 170, 232, 255), IM_COL32(226, 214, 236, 255)}, {IM_COL32(24, 28, 66, 255), IM_COL32(88, 56, 142, 255)}};
        const auto dim = [&](ImU32 c) { return dark ? IM_COL32((c & 255) * 6 / 10, (c >> 8 & 255) * 6 / 10, (c >> 16 & 255) * 6 / 10, 255) : c; };
        grad(dl, sa, sb, dim(kWalls[u.wall][0]), dim(kWalls[u.wall][1]), in_round);

        // --- the home screen
        const int apps[] = {1, 2, 3, 7, 14, 15, 6, 16, 11, 5, 4, 9, 8, 12, 13, 20};
        const auto icon = [&](ImDrawList* d, int a, ImVec2 p, float side) {
            const std::pair<ImU32, ImU32> c = a == 1    ? std::pair(IM_COL32(255, 178, 62, 255), IM_COL32(238, 122, 34, 255))
                                              : a == 2  ? std::pair(IM_COL32(246, 98, 84, 255), IM_COL32(206, 50, 58, 255))
                                              : a == 3  ? std::pair(IM_COL32(86, 178, 240, 255), IM_COL32(36, 110, 208, 255))
                                              : a == 4  ? std::pair(IM_COL32(112, 204, 128, 255), IM_COL32(40, 146, 88, 255))
                                              : a == 5  ? std::pair(IM_COL32(255, 134, 110, 255), IM_COL32(226, 78, 92, 255))
                                              : a == 6  ? std::pair(IM_COL32(176, 116, 232, 255), IM_COL32(116, 66, 190, 255))
                                              : a == 7  ? std::pair(IM_COL32(74, 204, 194, 255), IM_COL32(22, 142, 150, 255))
                                              : a == 8  ? std::pair(IM_COL32(134, 146, 170, 255), IM_COL32(82, 92, 116, 255))
                                              : a == 9  ? std::pair(IM_COL32(124, 138, 246, 255), IM_COL32(74, 80, 202, 255))
                                              : a == 11 ? std::pair(IM_COL32(158, 162, 172, 255), IM_COL32(96, 100, 112, 255))
                                              : a == 12 ? std::pair(IM_COL32(252, 210, 76, 255), IM_COL32(232, 166, 24, 255))
                                              : a == 16 ? std::pair(IM_COL32(92, 98, 112, 255), IM_COL32(44, 48, 58, 255))
                                              : a == 15 ? std::pair(IM_COL32(255, 196, 40, 255), IM_COL32(214, 118, 10, 255))
                                              : a == 14 ? std::pair(IM_COL32(120, 196, 84, 255), IM_COL32(52, 134, 62, 255))
                                              : a == 20 ? std::pair(IM_COL32(92, 214, 132, 255), IM_COL32(28, 156, 86, 255))
                                                        : std::pair(IM_COL32(62, 68, 84, 255), IM_COL32(28, 31, 40, 255));
            grad(d, p, ImVec2(p.x + side, p.y + side), c.first, c.second, side * 0.27f);
            const ImVec2 m(p.x + side * 0.5f, p.y + side * 0.5f);
            const float q = side * 0.1f;
            const ImU32 low = c.second;
            const auto P = [&](float px, float py) { return ImVec2(m.x + px * q, m.y + py * q); };
            const auto box = [&](float x0, float y0, float x1, float y1, ImU32 col, float r) { d->AddRectFilled(P(x0, y0), P(x1, y1), col, r * q); };
            const auto dot = [&](float px, float py, float r, ImU32 col) { d->AddCircleFilled(P(px, py), r * q, col); };
            const auto stroke = [&](float x0, float y0, float x1, float y1, float t, ImU32 col) { d->AddLine(P(x0, y0), P(x1, y1), col, t * q), dot(x0, y0, t * 0.5f, col), dot(x1, y1, t * 0.5f, col); };
            switch (a) {
            case 1: box(-2.4f, -1.3f, 2.4f, 2.6f, white, 0.6f), d->AddBezierQuadratic(P(-1.2f, -1.2f), P(0.f, -4.2f), P(1.2f, -1.2f), white, 0.55f * q), stroke(-1.1f, 0.7f, -0.2f, 1.6f, 0.5f, low), stroke(-0.2f, 1.6f, 1.3f, -0.2f, 0.5f, low); break;
            case 2: box(-2.3f, -2.7f, 2.3f, 2.f, white, 0.8f), box(-1.7f, -1.9f, 1.7f, 0.1f, low, 0.3f), dot(-1.3f, 1.1f, 0.4f, low), dot(1.3f, 1.1f, 0.4f, low), box(-1.9f, 1.8f, -0.9f, 2.8f, white, 0.3f), box(0.9f, 1.8f, 1.9f, 2.8f, white, 0.3f); break;
            case 3: d->AddQuadFilled(P(-1.5f, -1.9f), P(1.5f, -1.9f), P(2.3f, 0.2f), P(-2.3f, 0.2f), white), d->AddQuadFilled(P(-1.2f, -1.4f), P(1.2f, -1.4f), P(1.6f, -0.1f), P(-1.6f, -0.1f), low), box(-2.8f, -0.1f, 2.8f, 1.8f, white, 0.6f), dot(-1.8f, 0.8f, 0.45f, low), dot(1.8f, 0.8f, 0.45f, low), box(-2.5f, 1.5f, -1.4f, 2.6f, white, 0.3f), box(1.4f, 1.5f, 2.5f, 2.6f, white, 0.3f); break;
            case 4: d->AddTriangleFilled(P(-3.f, 0.f), P(0.f, -2.8f), P(3.f, 0.f), white), box(-2.1f, -0.3f, 2.1f, 2.5f, white, 0.4f), box(-0.6f, 0.8f, 0.6f, 2.5f, low, 0.2f); break;
            case 5: stroke(-1.7f, -2.4f, -1.7f, 2.4f, 0.55f, white), stroke(-2.5f, -2.4f, -2.5f, -0.7f, 0.4f, white), stroke(-0.9f, -2.4f, -0.9f, -0.7f, 0.4f, white), stroke(-2.4f, -0.6f, -1.f, -0.6f, 0.5f, white), d->AddEllipseFilled(P(1.5f, -1.1f), ImVec2(1.05f * q, 1.6f * q), white), stroke(1.5f, 0.f, 1.5f, 2.4f, 0.55f, white); break;
            case 6: dot(-1.8f, 1.9f, 0.9f, white), dot(1.8f, -1.9f, 0.9f, white), d->AddBezierCubic(P(-1.8f, 1.9f), P(2.8f, 2.4f), P(-2.8f, -2.4f), P(1.8f, -1.9f), white, 0.55f * q), dot(-1.8f, 1.9f, 0.4f, low), dot(1.8f, -1.9f, 0.4f, low); break;
            case 7: dot(0.f, -0.8f, 1.9f, white), d->AddTriangleFilled(P(-1.65f, 0.1f), P(1.65f, 0.1f), P(0.f, 2.9f), white), dot(0.f, -0.8f, 0.8f, low); break;
            case 8: box(-2.5f, -2.3f, 2.5f, 2.3f, white, 0.6f), d->AddTriangleFilled(P(-0.9f, -1.2f), P(-0.9f, 1.2f), P(1.3f, 0.f), low); break;
            case 9: dot(0.f, -1.1f, 1.3f, white), d->PathArcTo(P(0.f, 2.9f), 2.4f * q, 3.1416f, 6.2832f), d->PathFillConvex(white); break;
            case 11: stroke(-2.3f, -1.5f, 2.3f, -1.5f, 0.45f, white), stroke(-2.3f, 0.f, 2.3f, 0.f, 0.45f, white), stroke(-2.3f, 1.5f, 2.3f, 1.5f, 0.45f, white), dot(1.f, -1.5f, 0.75f, white), dot(-1.f, 0.f, 0.75f, white), dot(0.5f, 1.5f, 0.75f, white); break;
            // (a hook)
            case 16: box(-2.5f, -1.4f, 2.5f, 2.1f, white, 0.5f), box(-0.9f, -2.1f, 0.9f, -1.2f, white, 0.3f), dot(0.f, 0.35f, 1.3f, low), dot(0.f, 0.35f, 0.8f, white); break;
            case 15: box(-0.5f, -3.f, 0.5f, -1.4f, white, 0.25f), dot(0.f, -1.1f, 0.75f, white), stroke(0.f, -1.f, 0.f, 0.5f, 0.6f, white), d->PathArcTo(P(-0.7f, 1.1f), 1.35f * q, -0.7f, 3.3f), d->PathStroke(white, 0, 0.7f * q), dot(0.f, -1.1f, 0.3f, low); break;
            case 14: d->AddQuadFilled(P(-1.9f, -1.2f), P(1.9f, -1.2f), P(1.4f, 2.5f), P(-1.4f, 2.5f), white), box(-2.3f, -2.3f, 2.3f, -1.4f, white, 0.35f), box(-0.7f, -3.f, 0.7f, -2.2f, white, 0.3f), stroke(-0.6f, -0.1f, -0.45f, 1.5f, 0.35f, low), stroke(0.6f, -0.1f, 0.45f, 1.5f, 0.35f, low); break;
            case 12: dot(0.f, -0.7f, 1.6f, white), box(-1.6f, -0.7f, 1.6f, 1.1f, white, 0.f), box(-2.3f, 0.9f, 2.3f, 1.6f, white, 0.35f), dot(0.f, 2.2f, 0.55f, white); break;
            case 20: box(-2.5f, -2.1f, 2.5f, 1.3f, white, 1.1f), d->AddTriangleFilled(P(-1.5f, 1.f), P(0.1f, 1.2f), P(-1.7f, 2.7f), white), dot(-1.2f, -0.4f, 0.35f, low), dot(0.f, -0.4f, 0.35f, low), dot(1.2f, -0.4f, 0.35f, low); break;
            default: box(-2.4f, -2.4f, -0.3f, -0.3f, white, 0.5f), box(0.3f, -2.4f, 2.4f, -0.3f, white, 0.5f), box(-2.4f, 0.3f, -0.3f, 2.4f, white, 0.5f), box(0.3f, 0.3f, 2.4f, 2.4f, IM_COL32(80, 214, 130, 255), 0.5f); break;
            }
        };
        const float status_h = fs * 2.4f;
        const auto duty = omsi::duty::current();
        ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.f);
        ImGui::BeginDisabled(u.shown != 0 || !s.phone);
        if (u.k < 1.f) {
            const float pad = fs * 0.9f, ww = (sw - pad * 3.f) * 0.5f, wh = fs * 5.f, wy = sa.y + status_h + fs * 0.3f;
            const ImU32 glass = dark ? IM_COL32(20, 22, 30, 150) : IM_COL32(255, 255, 255, 60);
            const ImVec2 a0(sa.x + pad, wy), a1(sa.x + pad * 2.f + ww, wy);
            dl->AddRectFilled(a0, ImVec2(a0.x + ww, a0.y + wh), glass, fs * 1.1f);
            dl->AddRectFilled(a1, ImVec2(a1.x + ww, a1.y + wh), glass, fs * 1.1f);
            // (the hour, the weather)
            std::snprintf(b, sizeof(b), "%02d:%02d", hour, minute);
            put(dl, strong, fs * 1.9f, ImVec2(a0.x + pad, a0.y + fs * 0.5f), ww - pad * 1.5f, white, b);
            const char* sky[6] = {i18n::tr_lit("Despejado"), i18n::tr_lit("Algo nublado"), i18n::tr_lit("Lluvia"), i18n::tr_lit("Nieve"), i18n::tr_lit("Niebla"), i18n::tr_lit("Tormenta")};
            put(dl, plain, fs * 0.85f, ImVec2(a0.x + pad, a0.y + fs * 2.9f), ww - pad * 1.5f, white, sky[(std::clamp)(panel.imgui_state().weather_id, 0, 5)]);
            std::snprintf(b, sizeof(b), "%02d/%02d", panel.imgui_state().sim_day, panel.imgui_state().sim_month);
            put(dl, plain, fs * 0.8f, ImVec2(a0.x + pad, a0.y + fs * 3.9f), ww - pad * 1.5f, IM_COL32(255, 255, 255, 190), b);
            if (s.on) {
                put(dl, strong, fs * 1.4f, ImVec2(a1.x + pad, a1.y + fs * 0.6f), ww - pad * 1.5f, white, story_money(s.money));
                std::snprintf(b, sizeof(b), "%s %d", i18n::tr_lit("Nivel"), story_level());
                put(dl, plain, fs * 0.85f, ImVec2(a1.x + pad, a1.y + fs * 2.4f), ww - pad * 1.5f, white, b);
                const float bx0 = a1.x + pad, bx1 = a1.x + ww - pad, by = a1.y + fs * 3.9f;
                dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx1, by + fs * 0.35f), IM_COL32(255, 255, 255, 70), fs * 0.2f);
                dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx0 + (std::max)(fs * 0.35f, (bx1 - bx0) * static_cast<float>(s.xp % 400) / 400.f), by + fs * 0.35f), white, fs * 0.2f);
            } else {
                const char* modes[4] = {i18n::tr_lit("A pie"), i18n::tr_lit("Coche propio"), i18n::tr_lit("Trabajo"), i18n::tr_lit("Línea de colectivo")};
                put(dl, strong, fs * 1.05f, ImVec2(a1.x + pad, a1.y + fs * 0.7f), ww - pad * 1.5f, white, modes[(std::clamp)(play_shared.mode, 0, 3)]);
                put(dl, plain, fs * 0.85f, ImVec2(a1.x + pad, a1.y + fs * 2.4f), ww - pad * 1.5f, IM_COL32(255, 255, 255, 200), s.map);
            }
            // (the first four in the dock, the rest above)
            const float cell = (sw - pad) / 4.f, side = (std::min)(cell * 0.74f, fs * 3.5f), dock_h = side + fs * 1.4f, gy = wy + wh + fs * 1.1f;
            const ImVec2 da(sa.x + fs * 0.6f, sb.y - dock_h - fs * 0.7f), db(sb.x - fs * 0.6f, sb.y - fs * 0.7f);
            dl->AddRectFilled(da, db, dark ? IM_COL32(40, 42, 52, 160) : IM_COL32(255, 255, 255, 80), fs * 1.8f);
            int n = 0;
            for (const int a : apps) {
                if (!has(a)) continue;
                const int i = n++;
                const bool dock = i < 4;
                const int g = dock ? i : i - 4;
                const float cx = sa.x + pad * 0.5f + cell * (static_cast<float>(g % 4) + 0.5f);
                const ImVec2 p(cx - side * 0.5f, dock ? da.y + (dock_h - side) * 0.5f : gy + static_cast<float>(g / 4) * (side + fs * 2.3f));
                ImGui::PushID(a);
                if (hit("##i", p, ImVec2(side, side), side * 0.27f)) {
                    if (a == 16) play_shared.photo = 6, phone_sound(Cue::PhoneNotice); // (the camera: the picture is what one sees)
                    else s.app = a, u.step = 0;
                }
                if (ImGui::IsItemActive()) dl->AddRectFilled(p, ImVec2(p.x + side, p.y + side), IM_COL32(0, 0, 0, 60), side * 0.27f);
                if (a == u.shown || (!u.shown && ImGui::IsItemFocused())) u.from = ImVec2(cx - sa.x, p.y + side * 0.5f - sa.y);
                ImGui::PopID();
                icon(dl, a, p, side);
                if (!dock) put(dl, plain, fs * 0.78f, ImVec2(cx - cell * 0.5f, p.y + side + fs * 0.25f), cell, white, name_of(a), 0.5f);
                if (a == s.app && !u.shown) u.from = ImVec2(cx - sa.x, p.y + side * 0.5f - sa.y);
                const int marks = a == 12 ? story_unread : a == 20 ? online_unread() : 0;
                if (marks > 0) {
                    dl->AddCircleFilled(ImVec2(p.x + side - fs * 0.1f, p.y + fs * 0.1f), fs * 0.6f, IM_COL32(232, 56, 52, 255));
                    put(dl, strong, fs * 0.75f, ImVec2(p.x + side - fs * 0.7f, p.y - fs * 0.32f), fs * 1.2f, white, std::to_string((std::min)(marks, 9)), 0.5f);
                }
            }
            // what is going on now
            std::string what, more;
            int drop = 0;
            if (s.on && s.line_at) {
                what = std::string(i18n::tr_lit("Línea")) + " " + s.line.pick.number;
                more = s.line_at == 1 ? i18n::tr_lit("Andá a la primera parada.") : s.line_at == 2 ? i18n::tr_lit("Tu colectivo está en la parada: subite con F7.") : s.line_at == 3 ? i18n::tr_lit("Estás haciendo un recorrido de línea.") : i18n::tr_lit("Listo: estacioná, bajate con F7 y dejá el colectivo ahí.");
                drop = s.line_at < 4 ? 1 : 0;
            } else if (duty.active) {
                what = std::string(i18n::tr_lit("Línea")) + " " + duty.line;
                more = duty.next_stop >= 0 && duty.next_stop < static_cast<int>(duty.stops.size()) ? std::string(i18n::tr_lit("Próxima parada")) + ": " + duty.stops[static_cast<std::size_t>(duty.next_stop)].name : duty.destination;
                drop = 2;
            } else if (s.job != StoryJob::None && s.job != StoryJob::Offer) {
                what = std::string(s.job_kind ? story_thing(s.job_kind, s.ord.thing) : i18n::tr_lit("Pasajero")) + "  " + story_money(s.pay);
                more = story_shared.name;
                drop = 3;
            } else if (story_shared.goal) {
                what = i18n::tr_lit("Cómo llegar"), more = story_shared.name + "  " + story_dist(dist_to(story_shared.wx, story_shared.wy)), drop = 4;
            } else if (phone_trip.at) {
                what = i18n::tr_lit("Preparando tu colectivo…");
            }
            const float rows = static_cast<float>((std::max)(0, n - 4 + 3) / 4), cy = da.y - fs * 5.f;
            if (!what.empty() && gy + rows * (side + fs * 2.3f) < cy + fs * 0.3f) {
                const ImVec2 c0(sa.x + pad, cy), c1(sb.x - pad, cy + fs * 4.4f);
                dl->AddRectFilled(c0, c1, dark ? IM_COL32(20, 22, 30, 190) : IM_COL32(255, 255, 255, 225), fs * 1.1f);
                const ImU32 t0 = dark ? white : IM_COL32(20, 22, 28, 255);
                const float bw = fs * 4.6f;
                put(dl, strong, fs, ImVec2(c0.x + pad, c0.y + fs * 0.5f), c1.x - c0.x - pad * 2.f, t0, what);
                put(dl, plain, fs * 0.82f, ImVec2(c0.x + pad, c0.y + fs * 1.8f), c1.x - c0.x - pad * 2.f, dark ? IM_COL32(200, 204, 214, 255) : IM_COL32(80, 86, 100, 255), more);
                if (drop) {
                    const ImVec2 bp(c1.x - pad - bw, c1.y - fs * 1.7f);
                    dl->AddRectFilled(bp, ImVec2(bp.x + bw, bp.y + fs * 1.4f), IM_COL32(222, 62, 56, 255), fs * 0.7f);
                    put(dl, strong, fs * 0.82f, ImVec2(bp.x, bp.y + fs * 0.2f), bw, white, i18n::tr_lit("Dejar"), 0.5f);
                    if (hit("##drop", bp, ImVec2(bw, fs * 1.4f), fs * 0.7f)) {
                        if (drop == 1) story_line_drop(true);
                        else if (drop == 2) omsi::duty::stop();
                        else if (drop == 3) story_drop_job(true);
                        else s.nav = false, story_shared.goal = false;
                    }
                }
            }
        }
        ImGui::EndDisabled();
        ImGui::PopStyleVar();

        // --- the app, out of its icon
        if (u.k > 0.f) {
            const float e = ease(u.k);
            const ImVec2 c(sa.x + u.from.x, sa.y + u.from.y);
            const auto mix = [&](float p, float q) { return p + (q - p) * e; };
            const float half = fs * 1.6f;
            dl->AddRectFilled(ImVec2(mix(c.x - half, sa.x), mix(c.y - half, sa.y)), ImVec2(mix(c.x + half, sb.x), mix(c.y + half, sb.y)), fade(bg, (std::min)(1.f, u.k * 4.f)), mix(fs, in_round));
        }
        const float seen = (std::clamp)((u.k - 0.55f) / 0.45f, 0.f, 1.f);
        if (u.shown && seen > 0.f) {
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * seen);
            const float pad = fs * 0.9f, top = sa.y + status_h;
            bool back = false;
            {
                const ImVec2 p(sa.x + fs * 0.5f, top);
                back = hit("##back", p, ImVec2(fs * 2.2f, fs * 2.2f), fs * 1.1f);
                const ImVec2 v[3] = {ImVec2(p.x + fs * 1.3f, p.y + fs * 0.6f), ImVec2(p.x + fs * 0.8f, p.y + fs * 1.1f), ImVec2(p.x + fs * 1.3f, p.y + fs * 1.6f)};
                dl->AddPolyline(v, 3, fade(accent, seen), ImDrawFlags_None, fs * 0.17f);
                put(dl, strong, fs * 1.35f, ImVec2(p.x + fs * 2.5f, p.y + fs * 0.25f), sw - fs * 3.8f, ink, name_of(u.shown));
                if (s.on && (u.shown <= 6)) put(dl, strong, fs, ImVec2(sb.x - fs * 7.f, p.y + fs * 0.5f), fs * 6.f, s.money < 0.0 ? bad : good, story_money(s.money), 1.f);
            }
            ImGui::SetCursorScreenPos(ImVec2(sa.x + pad, top + fs * 2.6f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad * 0.9f, pad * 0.8f));
            ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 0.45f);
            ImGui::BeginDisabled(!same || !s.phone);
            const ImGuiWindowFlags inner = nav;
            if (ImGui::BeginChild("##app", ImVec2(sw - pad * 2.f, sb.y - fs * 1.7f - (top + fs * 2.6f)), ImGuiChildFlags_NavFlattened, inner)) {
                const auto wrap = [&](const std::string& said, bool dull = false) {
                    const std::string t = omsi::text::on_screen(said);
                    ImGui::PushTextWrapPos(0.f);
                    if (dull) ImGui::PushStyleColor(ImGuiCol_Text, faint);
                    ImGui::TextUnformatted(t.c_str());
                    if (dull) ImGui::PopStyleColor();
                    ImGui::PopTextWrapPos();
                };
                const auto head = [&](const char* t) {
                    ImGui::Dummy(ImVec2(1.f, fs * 0.2f));
                    ImGui::PushStyleColor(ImGuiCol_Text, faint);
                    ImGui::TextUnformatted(t);
                    ImGui::PopStyleColor();
                };
                const auto card_in = [&](const char* id) {
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, card);
                    ImGui::BeginChild(id, ImVec2(0.f, 0.f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened, inner | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                    ImGui::PopStyleColor();
                };
                const auto card_out = [] { ImGui::EndChild(); };
                // the button that matters
                const auto main_button = [&](const char* t, bool ok, ImU32 col, float width = -1.f) {
                    ImGui::BeginDisabled(!ok);
                    ImGui::PushStyleColor(ImGuiCol_Button, col), ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col), ImGui::PushStyleColor(ImGuiCol_ButtonActive, col), ImGui::PushStyleColor(ImGuiCol_Text, white);
                    const bool on = ImGui::Button(t, ImVec2(width, fs * 2.1f));
                    ImGui::PopStyleColor(4);
                    ImGui::EndDisabled();
                    return on;
                };
                const auto deep = dark ? IM_COL32(38, 104, 222, 255) : accent;
                // a row to press: its name, what it says on the right, a small arrow
                const auto row = [&](const char* id, const std::string& t, const std::string& right, const std::string& under = {}, bool arrow = true, bool on = false) {
                    const float rh = under.empty() ? fs * 2.5f : fs * 3.4f, rw = ImGui::GetContentRegionAvail().x;
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    ImDrawList* d = ImGui::GetWindowDrawList();
                    d->AddRectFilled(p, ImVec2(p.x + rw, p.y + rh), fade(card, ImGui::GetStyle().Alpha), fs * 0.8f);
                    if (on) d->AddRect(p, ImVec2(p.x + rw, p.y + rh), fade(accent, ImGui::GetStyle().Alpha), fs * 0.8f, 0, 2.f);
                    const float ts = right.empty() ? 0.f : plain->CalcTextSizeA(fs * 0.9f, FLT_MAX, 0.f, right.c_str()).x + fs * 0.5f, end = arrow ? fs * 1.4f : fs * 0.8f;
                    put(d, under.empty() ? plain : strong, fs, ImVec2(p.x + fs * 0.9f, p.y + fs * 0.62f), rw - ts - end - fs * 0.9f, ink, t);
                    if (!under.empty()) put(d, plain, fs * 0.82f, ImVec2(p.x + fs * 0.9f, p.y + fs * 1.95f), rw - end - fs * 0.9f, faint, under);
                    if (!right.empty()) put(d, plain, fs * 0.9f, ImVec2(p.x + rw - end - ts, p.y + fs * 0.68f), ts, faint, right, 1.f);
                    if (arrow) {
                        const float cx = p.x + rw - fs * 0.9f, cy = p.y + rh * 0.5f;
                        const ImVec2 v[3] = {ImVec2(cx, cy - fs * 0.32f), ImVec2(cx + fs * 0.3f, cy), ImVec2(cx, cy + fs * 0.32f)};
                        d->AddPolyline(v, 3, fade(faint, ImGui::GetStyle().Alpha), ImDrawFlags_None, fs * 0.12f);
                    }
                    ImGui::PushID(id); // (its name is drawn above: the button itself shows none)
                    const bool go = hit("##row", p, ImVec2(rw, rh), fs * 0.8f);
                    ImGui::PopID();
                    return go;
                };
                // a picture over the whole width, in the shape of a wide photograph
                const auto banner = [&](const ui::TexturePreview& pv, float tall = 0.44f) {
                    const float rw = ImGui::GetContentRegionAvail().x;
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    story_picture(ImGui::GetWindowDrawList(), p, ImVec2(p.x + rw, p.y + rw * tall), pv, fs * 0.7f, ImGui::GetStyle().Alpha);
                    ImGui::Dummy(ImVec2(rw, rw * tall));
                };
                // a row with a vehicle's picture on its left
                const auto car_row = [&](const char* id, const std::string& t, const std::string& under, const std::string& file, bool on) {
                    const float rh = fs * 4.f, rw = ImGui::GetContentRegionAvail().x, pw = rh * 1.6f, al = ImGui::GetStyle().Alpha;
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    ImDrawList* d = ImGui::GetWindowDrawList();
                    if (ImGui::IsRectVisible(p, ImVec2(p.x + rw, p.y + rh))) {
                        d->AddRectFilled(p, ImVec2(p.x + rw, p.y + rh), fade(card, al), fs * 0.8f);
                        story_picture(d, ImVec2(p.x + fs * 0.3f, p.y + fs * 0.3f), ImVec2(p.x + pw, p.y + rh - fs * 0.3f), story_car_photo(file), fs * 0.6f, al);
                        if (on) d->AddRect(p, ImVec2(p.x + rw, p.y + rh), fade(accent, al), fs * 0.8f, 0, 2.f);
                        put(d, strong, fs * 0.95f, ImVec2(p.x + pw + fs * 0.6f, p.y + fs * (under.empty() ? 1.4f : 0.8f)), rw - pw - fs, ink, t);
                        if (!under.empty()) put(d, plain, fs * 0.82f, ImVec2(p.x + pw + fs * 0.6f, p.y + fs * 2.2f), rw - pw - fs, faint, under);
                    }
                    ImGui::PushID(id);
                    const bool go = hit("##row", p, ImVec2(rw, rh), fs * 0.8f);
                    ImGui::PopID();
                    return go;
                };
                const auto toggle = [&](const char* t, bool& v) {
                    const float rh = fs * 2.5f, rw = ImGui::GetContentRegionAvail().x;
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    ImDrawList* d = ImGui::GetWindowDrawList();
                    d->AddRectFilled(p, ImVec2(p.x + rw, p.y + rh), fade(card, ImGui::GetStyle().Alpha), fs * 0.8f);
                    put(d, plain, fs, ImVec2(p.x + fs * 0.9f, p.y + fs * 0.62f), rw - fs * 4.6f, ink, t);
                    const float kw = fs * 2.5f, kh = fs * 1.45f;
                    const ImVec2 k0(p.x + rw - kw - fs * 0.8f, p.y + (rh - kh) * 0.5f);
                    ImGui::PushID(t);
                    const bool on = hit("##t", p, ImVec2(rw, rh), fs * 0.8f);
                    float* at_k = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("##k"), v ? 1.f : 0.f);
                    ImGui::PopID();
                    if (on) v = !v;
                    *at_k += ((v ? 1.f : 0.f) - *at_k) * (std::min)(1.f, dt * 16.f);
                    d->AddRectFilled(k0, ImVec2(k0.x + kw, k0.y + kh), fade(soft, ImGui::GetStyle().Alpha), kh * 0.5f);
                    d->AddRectFilled(k0, ImVec2(k0.x + kw, k0.y + kh), fade(IM_COL32(52, 190, 100, 255), ImGui::GetStyle().Alpha * *at_k), kh * 0.5f);
                    d->AddCircleFilled(ImVec2(k0.x + kh * 0.5f + (kw - kh) * *at_k, k0.y + kh * 0.5f), kh * 0.41f, fade(white, ImGui::GetStyle().Alpha));
                    return on;
                };
                const auto segments = [&](int& at_i, std::initializer_list<const char*> names) {
                    const float rw = ImGui::GetContentRegionAvail().x, cw = rw / static_cast<float>(names.size()), rh = fs * 2.f;
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    ImDrawList* d = ImGui::GetWindowDrawList();
                    d->AddRectFilled(p, ImVec2(p.x + rw, p.y + rh), fade(soft, ImGui::GetStyle().Alpha), rh * 0.4f);
                    at_i = (std::clamp)(at_i, 0, static_cast<int>(names.size()) - 1);
                    int i = 0, got = -1;
                    for (const char* t : names) {
                        const ImVec2 q(p.x + cw * static_cast<float>(i), p.y);
                        if (i == at_i) d->AddRectFilled(ImVec2(q.x + 2.f, q.y + 2.f), ImVec2(q.x + cw - 2.f, q.y + rh - 2.f), fade(dark ? IM_COL32(88, 92, 106, 255) : white, ImGui::GetStyle().Alpha), rh * 0.36f);
                        put(d, i == at_i ? strong : plain, fs * 0.88f, ImVec2(q.x + 4.f, q.y + rh * 0.5f - fs * 0.55f), cw - 8.f, ink, t, 0.5f);
                        ImGui::PushID(i);
                        if (hit("##seg", q, ImVec2(cw, rh), rh * 0.4f) && i != at_i) got = i;
                        ImGui::PopID();
                        ++i;
                    }
                    if (got >= 0) at_i = got, phone_sound(Cue::PhoneSlide, 1.12f), ImGui::SetScrollY(0.f);
                    return got >= 0;
                };
                const auto search = [&] {
                    ImGui::SetNextItemWidth(-1.f);
                    ImGui::InputTextWithHint("##find", i18n::tr_lit("Buscar"), u.find, sizeof(u.find));
                };
                const auto low = [](std::string t) {
                    for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    return t;
                };
                const std::string want = low(u.find);
                const auto wanted = [&](const std::string& t) { return want.empty() || low(t).find(want) != std::string::npos; };
                const auto stars = [&](double v) {
                    ImDrawList* d = ImGui::GetWindowDrawList();
                    const ImVec2 o = ImGui::GetCursorScreenPos();
                    const float r = fs * 0.42f;
                    for (int i = 0; i < 5; ++i) {
                        ImVec2 p[10];
                        for (int k = 0; k < 10; ++k) {
                            const float a = -1.5708f + static_cast<float>(k) * 0.62832f, q = k % 2 ? r * 0.45f : r;
                            p[k] = ImVec2(o.x + r + static_cast<float>(i) * r * 2.3f + std::cos(a) * q, o.y + fs * 0.55f + std::sin(a) * q);
                        }
                        d->AddConcavePolyFilled(p, 10, fade(v >= i + 0.75 ? IM_COL32(246, 184, 40, 255) : v >= i + 0.25 ? IM_COL32(196, 158, 80, 255) : soft, ImGui::GetStyle().Alpha));
                    }
                    ImGui::Dummy(ImVec2(r * 11.5f, fs));
                };
                const auto bar = [&](float v, ImU32 col) {
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, col);
                    ImGui::ProgressBar(story_part(v), ImVec2(-1.f, fs * 0.4f), "");
                    ImGui::PopStyleColor();
                };
                const auto tinted = [&](ImU32 col, const std::string& t) {
                    ImGui::PushStyleColor(ImGuiCol_Text, col);
                    ImGui::PushTextWrapPos(0.f);
                    ImGui::TextUnformatted(t.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::PopStyleColor();
                };
                bool mine = false;
                const int kind = driving ? story_vehicle(mine) : -1;
                switch (u.shown) {
                case 1: { // the orders about here
                    const bool was = s.available;
                    if (toggle(i18n::tr_lit("Avisarme de pedidos"), s.available) && !was) s.next_offer = now + 4.0;
                    const char* why = nullptr;
                    if (refuse.at || tow.at) why = i18n::tr_lit("Primero terminá el trabajo que tenés.");
                    else if (s.line_at == 3 || duty.active) why = i18n::tr_lit("Estás haciendo un recorrido de línea.");
                    else if (kind < 0) why = i18n::tr_lit("Subite a un vehículo tuyo o alquilado para aceptar.");
                    else if (kind == 4) why = i18n::tr_lit("Con un colectivo se trabaja en las líneas: app Colectivos.");
                    else if (!mine) why = i18n::tr_lit("Este vehículo no es tuyo: compralo o alquilalo en Vehículos.");
                    else if (s.job != StoryJob::None && s.job != StoryJob::Offer) why = i18n::tr_lit("Primero terminá el trabajo que tenés.");
                    if (why) tinted(warn, why);
                    // (why there is more of one thing than of another)
                    if (story_wet()) wrap(i18n::tr_lit("Está lloviendo o nevando: hay más pedidos, pagan más y los plazos son más largos."), true);
                    else if (story_rush()) wrap(i18n::tr_lit("Hora pico: hay más viajes y más tránsito."), true);
                    else if (story_night()) wrap(i18n::tr_lit("De noche pagan más, sobre todo los viajes."), true);
                    if (s.orders.empty()) wrap(i18n::tr_lit("Buscando pedidos…"), true);
                    for (std::size_t i = 0; i < s.orders.size(); ++i) {
                        const auto& o = s.orders[i];
                        const bool can = !why && (o.kind != 0 || kind == 1 || kind == 2) && (o.kind != 1 || kind <= 2);
                        ImGui::PushID(o.who.c_str());
                        card_in("##order");
                        banner(story_job_photo(o.kind, o.thing), 0.36f);
                        const float rw = ImGui::GetContentRegionAvail().x;
                        const ImVec2 p = ImGui::GetCursorScreenPos();
                        put(ImGui::GetWindowDrawList(), strong, fs * 1.05f, p, rw * 0.72f, ink, story_thing(o.kind, o.thing));
                        put(ImGui::GetWindowDrawList(), strong, fs * 1.05f, p, rw, good, story_money(o.pay), 1.f);
                        ImGui::Dummy(ImVec2(rw, fs * 1.2f));
                        wrap(o.who + ", " + story_order_tags(o), true);
                        wrap(std::string(i18n::tr_lit("Hasta el pedido")) + ": " + story_dist(dist_to(o.ax, o.ay)) + "  " + o.a_name, true);
                        wrap(std::string(i18n::tr_lit("Recorrido")) + ": " + story_dist(o.km * 1000.0) + "  " + o.b_name, true);
                        const int limit = static_cast<int>(story_limit(o, kind < 0 || kind == 4 ? 2 : kind));
                        std::snprintf(b, sizeof(b), "%s: %d:%02d", i18n::tr_lit("Plazo"), limit / 60, limit % 60);
                        wrap(b, true);
                        const bool take = main_button(i18n::tr_lit("Aceptar"), can, deep);
                        if (!why && !can) wrap(i18n::tr_lit("No se puede con este vehículo."), true);
                        card_out();
                        ImGui::PopID();
                        if (take) {
                            if (s.line_at) story_line_drop(false);
                            story_take(StoryOrder(o));
                            s.orders.erase(s.orders.begin() + static_cast<std::ptrdiff_t>(i));
                            story_accept(now, x, y);
                            story_phone_set(false);
                            break;
                        }
                    }
                    wrap(i18n::tr_lit("Bici: comida y paquetes. Moto y auto: también pasajeros. Furgoneta: paquetes. La moto gasta mucho menos que el auto."), true);
                    break;
                }
                case 2: { // the lines
                    int& seg = u.seg[2];
                    if (duty.active && !duty.stops.empty() && u.step == 0) { // the way one is driving, stop by stop
                        head(i18n::tr_lit("Mi recorrido"));
                        card_in("##way");
                        wrap(std::string(i18n::tr_lit("Línea")) + " " + duty.line + "  >  " + duty.destination);
                        for (int i = 0; i < static_cast<int>(duty.stops.size()); ++i) {
                            const auto& q = duty.stops[static_cast<std::size_t>(i)];
                            if (!q.stops) continue;
                            std::string hour;
                            if (const float at = q.dep_s >= 0.f ? q.dep_s : q.arr_s; at >= 0.f && duty.departure_s >= 0.0) {
                                const int m = static_cast<int>((duty.departure_s + at) / 60.0);
                                std::snprintf(b, sizeof(b), "%02d:%02d  ", m / 60 % 24, m % 60);
                                hour = b;
                            }
                            if (i == duty.next_stop && !duty.done) tinted(good, hour + q.name + "  <");
                            else wrap(hour + q.name, i < duty.next_stop || duty.done);
                        }
                        card_out();
                    }
                    if (s.on && u.step == 0) segments(seg, {i18n::tr_lit("La empresa"), i18n::tr_lit("Elegir yo")});
                    if (s.on && seg == 0) {
                        if (toggle(i18n::tr_lit("Trabajar fijo en la empresa"), s.employed)) s.dirty = true;
                        if (s.employed) {
                            std::snprintf(b, sizeof(b), i18n::tr_lit("Sueldo: %s por día, además de cada recorrido. Hoy: %d recorridos."), story_money(s.wage).c_str(), s.shift_trips);
                            wrap(b, true);
                        }
                        if (s.line_at) {
                            tinted(warn, i18n::tr_lit("Primero terminá el trabajo que tenés."));
                            break;
                        }
                        const std::string cur = omsi_bus ? story_rel(omsi_bus->bus_file) : std::string();
                        const bool own_bus = driving && kind == 4 && mine;
                        if (s.lines.empty()) wrap(s.scan.valid() ? i18n::tr_lit("Leyendo los vehículos…") : i18n::tr_lit("Este mapa no tiene horarios, o no hay líneas libres ahora."), true);
                        for (std::size_t i = 0; i < s.lines.size(); ++i) {
                            const auto& l = s.lines[i];
                            ImGui::PushID(static_cast<int>(i));
                            card_in("##line");
                            if (!l.bus.empty()) banner(story_car_photo(l.bus));
                            const int leaves = static_cast<int>(l.pick.departure_s / 60.0);
                            std::snprintf(b, sizeof(b), "%s %s   %02d:%02d", i18n::tr_lit("Línea"), l.pick.number.c_str(), leaves / 60 % 24, leaves % 60);
                            const float rw = ImGui::GetContentRegionAvail().x;
                            const ImVec2 p = ImGui::GetCursorScreenPos();
                            put(ImGui::GetWindowDrawList(), strong, fs * 1.05f, p, rw * 0.72f, ink, b);
                            put(ImGui::GetWindowDrawList(), strong, fs * 1.05f, p, rw, good, story_money(own_bus ? l.pay * 1.5 : l.pay), 1.f);
                            ImGui::Dummy(ImVec2(rw, fs * 1.2f));
                            wrap(l.pick.from + "  >  " + l.pick.terminus);
                            std::snprintf(b, sizeof(b), i18n::tr_lit("%.1f km, %d paradas. Está a %s."), l.km, l.pick.stop_count, story_dist(dist_to(l.x, l.y)).c_str());
                            wrap(b, true);
                            if (!l.bus.empty()) {
                                int troubles = 0;
                                const std::string how = story_troubles(l.state, &troubles);
                                wrap(l.bus_name, true);
                                tinted(troubles ? warn : good, std::string(i18n::tr_lit("Estado")) + ": " + how);
                            }
                            const bool busy = refuse.at || tow.at || (s.job != StoryJob::None && s.job != StoryJob::Offer);
                            int take = 0;
                            if (main_button(i18n::tr_lit("Aceptar"), !busy && !l.bus.empty(), deep)) take = 1;
                            if (own_bus && main_button(i18n::tr_lit("Con mi colectivo"), !busy, deep)) take = 2;
                            card_out();
                            ImGui::PopID();
                            if (take) {
                                StoryLine o = l;
                                if (take == 2) o.bus = cur;
                                story_line_take(o, take == 2, now);
                                s.app = 0;
                                break;
                            }
                        }
                        if (ImGui::Button(i18n::tr_lit("Buscar otras líneas"), ImVec2(-1.f, fs * 2.1f))) s.lines_t = -1e9, s.lines.clear();
                        break;
                    }
                    // any line of the map: the line, the way, the hour, the bus
                    if (duty_ui.list.empty() && omsi::tt::global_tt_man().ensure_loaded(cfg.global.root)) duty_refresh();
                    if (duty_ui.list.empty()) {
                        wrap(i18n::tr_lit("Este mapa no tiene horarios, así que no hay líneas para elegir. Podés andar libre con cualquier vehículo."), true);
                        break;
                    }
                    if (phone_trip.at) {
                        wrap(i18n::tr_lit("Preparando tu colectivo…"), true);
                        break;
                    }
                    const auto next = [&](int to) { u.step = to, u.find[0] = 0, ImGui::SetScrollY(0.f), phone_sound(Cue::PhoneSlide, 1.06f); };
                    if (u.step == 0) {
                        search();
                        for (std::size_t i = 0; i < duty_ui.line_names.size(); ++i) {
                            const std::string& l = duty_ui.line_names[i];
                            const std::string t = l.empty() ? std::string(i18n::tr_lit("Fuera de servicio")) : std::string(i18n::tr_lit("Línea")) + " " + l;
                            if (!wanted(t)) continue;
                            ImGui::PushID(static_cast<int>(i));
                            const bool go = row("##l", t, i < duty_ui.own_lines ? "" : i18n::tr_lit("sólo de la IA"));
                            ImGui::PopID();
                            if (go) {
                                duty_ui.line = l, duty_ui.chosen = true, duty_ui.q_trip[0] = 0;
                                duty_pick_line();
                                next(1);
                                break;
                            }
                        }
                    } else if (u.step == 1) {
                        if (duty_ui.days.size() > 1) {
                            head(i18n::tr_lit("Día"));
                            for (std::size_t i = 0; i < duty_ui.days.size(); ++i) {
                                ImGui::PushID(1000 + static_cast<int>(i));
                                const bool go = row("##d", duty_ui.days[i], "", {}, false, duty_ui.days[i] == duty_ui.day);
                                ImGui::PopID();
                                if (go) {
                                    duty_ui.day = duty_ui.days[i];
                                    duty_pick_day();
                                    break;
                                }
                            }
                        }
                        head(i18n::tr_lit("Recorrido"));
                        if (duty_ui.ways.size() > 8) search();
                        for (std::size_t i = 0; i < duty_ui.ways.size(); ++i) {
                            const auto& q = duty_ui.ways[i];
                            if (!wanted(q.from + " " + q.to)) continue;
                            const bool all = u.find[0] != 0;
                            if (!all && q.main) head(("→ " + omsi::text::on_screen(q.to)).c_str());
                            if (!all && !q.main && duty_ui.unfolded != q.group) { // (its branches and variants: one row that opens them)
                                if (!duty_ui.ways[i - 1].main) continue;
                                int n = 0;
                                for (const auto& w : duty_ui.ways) n += w.group == q.group && !w.main;
                                std::snprintf(b, sizeof(b), i18n::tr_lit("Ramales y variantes: %d"), n);
                                const std::string t = b;
                                ImGui::PushID(2000 + q.group);
                                if (row("##v", t, "")) duty_ui.unfolded = q.group;
                                ImGui::PopID();
                                continue;
                            }
                            std::snprintf(b, sizeof(b), i18n::tr_lit("%d viajes"), q.trips);
                            const std::string many = b;
                            ImGui::PushID(static_cast<int>(i));
                            const bool go = row("##w", q.to, many, q.from.empty() ? std::string(" ") : std::string(i18n::tr_lit("Desde")) + " " + q.from);
                            ImGui::PopID();
                            if (go) {
                                duty_ui.from = q.from, duty_ui.to = q.to;
                                duty_pick_time();
                                next(2);
                                break;
                            }
                        }
                    } else if (u.step == 2) {
                        head(i18n::tr_lit("Hora de salida"));
                        for (const int i : duty_ui.times) {
                            const auto& c = duty_ui.list[static_cast<std::size_t>(i)];
                            const int sec = static_cast<int>(c.departure_s);
                            if (sec >= 0) std::snprintf(b, sizeof(b), "%02d:%02d", sec / 3600 % 24, sec % 3600 / 60);
                            else std::snprintf(b, sizeof(b), "--:--");
                            const std::string t = b;
                            std::snprintf(b, sizeof(b), i18n::tr_lit("%d paradas"), c.stop_count);
                            ImGui::PushID(i);
                            const bool go = row("##t", t, b, {}, true, i == duty_ui.pick);
                            if (i == duty_ui.pick && u.active == 0 && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(0.4f);
                            ImGui::PopID();
                            if (go) {
                                duty_ui.pick = i;
                                next(3);
                                break;
                            }
                        }
                    } else if (duty_ui.pick >= 0 && duty_ui.pick < static_cast<int>(duty_ui.list.size())) {
                        const auto c = duty_ui.list[static_cast<std::size_t>(duty_ui.pick)];
                        card_in("##sum");
                        const int sec = (std::max)(0, static_cast<int>(c.departure_s));
                        std::snprintf(b, sizeof(b), "%s %s   %02d:%02d", i18n::tr_lit("Línea"), c.number.c_str(), sec / 3600 % 24, sec % 3600 / 60);
                        wrap(b);
                        wrap(c.from + "  >  " + c.terminus, true);
                        card_out();
                        const bool have = omsi_bus && omsi_bus->oo;
                        if (!have && u.bus.empty())
                            for (const auto& q : s.cars)
                                if (q.kind == 4) {
                                    u.bus = q.file;
                                    break;
                                }
                        if (main_button(i18n::tr_lit("Empezar el recorrido"), (have || !u.bus.empty()) && !pending_bus_spawn && slow && s.job == StoryJob::None && !s.line_at, deep)) {
                            phone_trip_start(c, u.bus, now);
                            s.app = 0;
                        }
                        head(i18n::tr_lit("Con qué colectivo"));
                        if (have && car_row("##cur", i18n::tr_lit("El que tengo"), story_u8(std::filesystem::u8path(omsi_bus->bus_file).stem()), story_rel(omsi_bus->bus_file), u.bus.empty())) u.bus.clear();
                        if (s.scan.valid()) wrap(i18n::tr_lit("Leyendo los vehículos…"), true);
                        search();
                        int n = 0;
                        for (const auto& q : s.cars) {
                            if (q.kind != 4 || !wanted(q.name + " " + q.file)) continue;
                            if (++n > 60) {
                                wrap(i18n::tr_lit("Hay más: escribí parte del nombre en el buscador."), true);
                                break;
                            }
                            if (car_row(q.file.c_str(), q.name, {}, q.file, story_same(u.bus, q.file))) u.bus = q.file;
                        }
                    } else {
                        u.step = 0;
                    }
                    break;
                }
                case 3: { // vehicles
                    const bool can = !pending_bus_spawn && slow && s.job == StoryJob::None && s.line_at != 3;
                    int& seg = u.seg[3];
                    if (s.on) segments(seg, {i18n::tr_lit("Míos"), i18n::tr_lit("Comprar"), i18n::tr_lit("Alquilar")});
                    if (s.on && seg == 0) {
                        std::string gone;
                        const auto one = [&](const std::string& f, bool rented) {
                            const auto* c = story_car(f);
                            StoryVeh* q = story_state(f);
                            if (!q) return;
                            ImGui::PushID(f.c_str());
                            card_in("##veh");
                            banner(story_car_photo(f));
                            wrap(c ? c->name : f);
                            const StoryDebt* owes = rented ? nullptr : story_debt("v;" + f);
                            const bool lease = owes && owes->left < 0.0;
                            tinted(rented || owes ? warn : good, rented || lease ? i18n::tr_lit("Alquilado") : i18n::tr_lit("Mío"));
                            if (lease) std::snprintf(b, sizeof(b), i18n::tr_lit("%s por día"), story_money(owes->daily).c_str()), wrap(b, true);
                            else if (owes) std::snprintf(b, sizeof(b), i18n::tr_lit("Debés %s: %s por día"), story_money(owes->left).c_str(), story_money(owes->daily).c_str()), wrap(b, true);
                            wrap(story_troubles(*q), true);
                            const int burns = story_burns(f);
                            if (burns) {
                                std::snprintf(b, sizeof(b), "%s %.0f %%", burns == 2 ? i18n::tr_lit("Batería") : i18n::tr_lit("Nafta"), static_cast<double>(q->fuel) * 100.0);
                                wrap(b, true);
                                bar(q->fuel, q->fuel < 0.15f ? bad : good);
                            }
                            const bool here = story_stands_here(f), home = q->home >= 0;
                            const bool close = !home && !q->map.empty() && q->map == s.map && dist_to(q->x, q->y) < 90.0;
                            const double tow = close || q->map.empty() ? 0.0 : 25.0;
                            std::snprintf(b, sizeof(b), "%s  %s", tow > 0.0 ? i18n::tr_lit("Traer con la grúa") : i18n::tr_lit("Traer acá"), story_money(tow).c_str());
                            if (main_button(here ? i18n::tr_lit("Ya está en el mapa") : b, can && !here && s.money >= tow, deep)) s.money -= tow, q->home = -1, s.dirty = true, story_bring(f);
                            if (rented || lease) {
                                ImGui::BeginDisabled(!can);
                                if (ImGui::Button(i18n::tr_lit("Devolver"), ImVec2(-1.f, fs * 2.f))) gone = f;
                                ImGui::EndDisabled();
                            } else if (c) {
                                const double worth = std::round(c->price * 0.6 * (0.4 + 0.3 * q->engine + 0.3 * q->brakes)) - (owes ? std::ceil(owes->left) : 0.0); // (what is owed comes off it)
                                std::snprintf(b, sizeof(b), "%s  %s", i18n::tr_lit("Vender"), story_money(worth).c_str());
                                ImGui::BeginDisabled(!can || here || s.money + worth < 0.0);
                                if (ImGui::Button(b, ImVec2(-1.f, fs * 2.f))) s.money += worth, gone = f;
                                ImGui::EndDisabled();
                            }
                            if (driving && q->fuel <= 0.03f && story_same(story_rel(omsi_bus->bus_file), f)) {
                                std::snprintf(b, sizeof(b), "%s  %s", i18n::tr_lit("Pedir auxilio: un poco de carga"), story_money(20).c_str());
                                if (ImGui::Button(b, ImVec2(-1.f, fs * 2.f))) s.money -= 20.0, q->fuel = 0.15f, s.dirty = true; // (on credit if need be: never stuck)
                            }
                            card_out();
                            ImGui::PopID();
                        };
                        if (!s.rented.empty()) {
                            const std::string f = s.rented;
                            one(f, true);
                            const auto* c = story_car(f);
                            std::snprintf(b, sizeof(b), i18n::tr_lit("%s por día de trabajo (24 min)"), story_money(c ? c->rent : 0).c_str());
                            const std::string by_day = b;
                            if (row("##share", i18n::tr_lit("25 % de lo que gano"), "", {}, false, s.rent_share)) s.rent_share = true, s.dirty = true;
                            if (row("##day", by_day, "", {}, false, !s.rent_share)) s.rent_share = false, s.dirty = true;
                        }
                        for (const auto& f : std::vector<std::string>(s.owned)) one(f, false);
                        if (s.rented.empty() && s.owned.empty()) wrap(i18n::tr_lit("Todavía no tenés vehículos. Alquilá uno para empezar: se paga con parte de lo que ganás."), true);
                        if (!gone.empty()) {
                            if (story_same(gone, s.rented)) {
                                const auto* c = story_car(gone);
                                if (!s.rent_share && c && s.day_s > 60.0) s.money -= c->rent; // (the day begun)
                                s.rented.clear(), s.day_s = 0.0;
                            } else {
                                std::erase_if(s.owned, [&](const std::string& o) { return story_same(o, gone); });
                                std::erase_if(s.debts, [&](const StoryDebt& o) { return story_same(o.what, "v;" + gone); });
                            }
                            if (!story_owns(gone)) story_forget(gone);
                            s.dirty = true;
                        }
                        break;
                    }
                    // what there is: to buy, to rent, or (without the story) to have brought
                    const bool buy = s.on && seg == 1, rent = s.on && seg == 2;
                    segments(s.show_kind, {i18n::tr_lit("Bicis"), i18n::tr_lit("Motos"), i18n::tr_lit("Autos"), i18n::tr_lit("Furgones"), i18n::tr_lit("Buses")});
                    search();
                    if (s.scan.valid()) wrap(i18n::tr_lit("Leyendo los vehículos…"), true);
                    if (rent && s.show_kind == 4) {
                        wrap(i18n::tr_lit("Los colectivos no se alquilan: la empresa te presta uno en cada línea."), true);
                        break;
                    }
                    if (buy && story_level() < story_needs_level(s.show_kind)) {
                        std::snprintf(b, sizeof(b), i18n::tr_lit("Se pueden comprar desde el nivel %d."), story_needs_level(s.show_kind));
                        tinted(warn, b);
                    }
                    if (rent) wrap(i18n::tr_lit("Al alquilar se dejan dos días pagos. Podés tener varios."), true);
                    if (buy) {
                        if (toggle(i18n::tr_lit("Pagar en cuotas"), s.on_terms)) s.dirty = true;
                        if (s.on_terms) wrap(i18n::tr_lit("Entrega del 30 % y el resto en 20 días, con un 10 % más."), true);
                    }
                    // (what is rented to them: the cheap ones first, better ones with every level)
                    const int lv = story_level() - 1;
                    const int most[5] = {1 << 30, 2000 + lv * 500, 9500 + lv * 1500, 18500 + lv * 1800, 0}, each[5] = {1, 500, 1500, 1800, 1};
                    static std::vector<const StoryCar*> s_rows;
                    s_rows.clear();
                    for (const auto& c : s.cars)
                        if (c.kind == s.show_kind && wanted(c.name + " " + c.file)) s_rows.push_back(&c);
                    if (s_rows.empty() && !s.scan.valid()) wrap(i18n::tr_lit("No hay ninguno de este tipo."), true);
                    const float ph = std::floor(ImGui::GetContentRegionAvail().x * 0.46f), rh = ph + fs * 4.9f; // (its picture, and what is under it)
                    std::string took;
                    ImGuiListClipper clip;
                    clip.Begin(static_cast<int>(s_rows.size()), rh + ImGui::GetStyle().ItemSpacing.y);
                    while (clip.Step())
                        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                            const StoryCar& c = *s_rows[static_cast<std::size_t>(i)];
                            ImGui::PushID(c.file.c_str());
                            const float rw = ImGui::GetContentRegionAvail().x, al = ImGui::GetStyle().Alpha;
                            const ImVec2 p = ImGui::GetCursorScreenPos();
                            ImDrawList* d = ImGui::GetWindowDrawList();
                            d->AddRectFilled(p, ImVec2(p.x + rw, p.y + rh), fade(card, al), fs * 0.8f);
                            story_picture(d, ImVec2(p.x + fs * 0.3f, p.y + fs * 0.3f), ImVec2(p.x + rw - fs * 0.3f, p.y + ph), story_car_photo(c.file), fs * 0.6f, al);
                            float tx = p.x + fs * 0.8f;
                            if (c.own) { // (ours)
                                const char* t = i18n::tr_lit("Nuevo");
                                const float tw = strong->CalcTextSizeA(fs * 0.75f, FLT_MAX, 0.f, t).x + fs * 0.8f;
                                d->AddRectFilled(ImVec2(tx, p.y + ph + fs * 0.45f), ImVec2(tx + tw, p.y + ph + fs * 1.55f), fade(deep, al), fs * 0.5f);
                                put(d, strong, fs * 0.75f, ImVec2(tx, p.y + ph + fs * 0.52f), tw, white, t, 0.5f);
                                tx += tw + fs * 0.4f;
                            }
                            put(d, strong, fs, ImVec2(tx, p.y + ph + fs * 0.4f), p.x + rw - fs * 0.6f - tx, ink, c.name);
                            const bool have = story_owns(c.file) || story_same(s.rented, c.file);
                            std::string left;
                            bool ok = false;
                            const char* verb = i18n::tr_lit("Traer acá");
                            if (buy) {
                                verb = have ? i18n::tr_lit("Ya es tuyo") : i18n::tr_lit("Comprar");
                                left = s.on_terms ? story_money(story_down(c.price)) + " + " + story_money(story_daily(c.price)) + "/24 min" : story_money(c.price);
                                ok = !have && s.money >= (s.on_terms ? story_down(c.price) : c.price) && story_level() >= story_needs_level(c.kind);
                            } else if (rent) {
                                verb = i18n::tr_lit("Alquilar");
                                std::snprintf(b, sizeof(b), i18n::tr_lit("%s por día"), story_money(c.rent).c_str());
                                left = b;
                                const bool too_good = c.price > most[c.kind];
                                if (too_good) std::snprintf(b, sizeof(b), "%s %d", i18n::tr_lit("Desde el nivel"), lv + 2 + (c.price - most[c.kind] - 1) / each[c.kind]), left = b;
                                ok = !have && !too_good && s.money >= c.rent * 2.0;
                            } else {
                                ok = can;
                            }
                            put(d, plain, fs * 0.95f, ImVec2(p.x + fs * 0.8f, p.y + ph + fs * 2.85f), rw * 0.5f, buy && s.money < (s.on_terms ? story_down(c.price) : c.price) ? bad : faint, left);
                            const float bw = rw * 0.42f;
                            ImGui::SetCursorScreenPos(ImVec2(p.x + rw - bw - fs * 0.6f, p.y + rh - fs * 2.6f));
                            if (main_button(verb, ok, deep, bw)) took = c.file;
                            ImGui::SetCursorScreenPos(p);
                            ImGui::Dummy(ImVec2(rw, rh));
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s", c.name.c_str(), c.file.c_str());
                            ImGui::PopID();
                        }
                    if (const StoryCar* c = took.empty() ? nullptr : story_car(took)) {
                        if (buy) {
                            s.money -= s.on_terms ? story_down(c->price) : c->price;
                            if (s.on_terms) story_owe("v;" + c->file, c->name, c->price * kStoryMore - story_down(c->price), story_daily(c->price));
                            s.owned.push_back(c->file);
                            s.dirty = true;
                            story_note(std::string(i18n::tr_lit("Compraste")) + ": " + c->name, 1);
                            if (can) story_bring(took);
                            seg = 0;
                        } else if (rent) {
                            s.money -= c->rent * 2.0;
                            if (s.rented.empty()) s.rented = c->file, s.day_s = 0.0;
                            else s.owned.push_back(c->file), story_owe("v;" + c->file, c->name, -1.0, c->rent); // (the others, by the day)
                            s.dirty = true;
                            story_note(std::string(i18n::tr_lit("Alquilaste")) + ": " + c->name, 1);
                            if (can) story_bring(took);
                            seg = 0;
                        } else {
                            story_bring(took);
                            s.app = 0;
                        }
                    }
                    break;
                }
                case 4: { // homes
                    if (!story_has_home()) wrap(i18n::tr_lit("Elegí tu primera casa en este mapa. La más sencilla no cuesta nada."));
                    else wrap(i18n::tr_lit("En tu casa dormís, comés, cargás la batería y guardás dos vehículos."), true);
                    bool any = false;
                    for (std::size_t i = 0; i < s.homes.size(); ++i) {
                        auto& p = s.homes[i];
                        if (p.map != s.map) continue;
                        any = true;
                        ImGui::PushID(static_cast<int>(i));
                        card_in("##home");
                        wrap(story_home_name(p.tier));
                        if (p.mine) tinted(good, p.let ? i18n::tr_lit("Mía, alquilada a otros") : i18n::tr_lit("Mía"));
                        StoryDebt* owes = p.mine ? story_debt(story_debt_home(p)) : nullptr;
                        if (owes) std::snprintf(b, sizeof(b), i18n::tr_lit("Debés %s: %s por día"), story_money(owes->left).c_str(), story_money(owes->daily).c_str()), wrap(b, true);
                        wrap((p.name != story_home_name(p.tier) ? p.name + "  " : std::string()) + story_dist(dist_to(p.x, p.y)), true);
                        if (p.mine) {
                            std::snprintf(b, sizeof(b), "%s %d/2", i18n::tr_lit("Garaje:"), story_garage_count(static_cast<int>(i)));
                            wrap(b, true);
                        }
                        if (ImGui::Button(i18n::tr_lit("Cómo llegar"), ImVec2(-1.f, fs * 2.f))) story_go_to(p, story_home_name(p.tier));
                        const double price = story_home_price(p);
                        if (!p.mine) {
                            std::snprintf(b, sizeof(b), "%s  %s", i18n::tr_lit("Comprar"), story_money(price).c_str());
                            if (main_button(b, s.money >= price, deep)) s.money -= price, p.mine = true, s.dirty = true, story_note(i18n::tr_lit("¡Tenés casa nueva!"), 1);
                            if (price > 0.0) {
                                std::snprintf(b, sizeof(b), "%s  %s + %s/24 min", i18n::tr_lit("En cuotas"), story_money(story_down(price)).c_str(), story_money(story_daily(price)).c_str());
                                ImGui::BeginDisabled(s.money < story_down(price));
                                if (ImGui::Button(b, ImVec2(-1.f, fs * 2.f))) s.money -= story_down(price), story_owe(story_debt_home(p), story_home_name(p.tier), price * kStoryMore - story_down(price), story_daily(price)), p.mine = true, story_note(i18n::tr_lit("¡Tenés casa nueva!"), 1);
                                ImGui::EndDisabled();
                            }
                        } else {
                            const bool in = houses.inside == static_cast<int>(i);
                            if (in && houses.room >= 0 && !p.let) { // its walls
                                std::snprintf(b, sizeof(b), "%s  %s", i18n::tr_lit("Pintar este cuarto"), story_money(30).c_str());
                                wrap(b, true);
                                static constexpr std::uint32_t kPaint[10] = {0xF4F1E8, 0xE6D7B8, 0xD9A77C, 0xC9605A, 0xE7B7C0, 0x9FB8D8, 0x5F86B3, 0xA9C7A0, 0x6E9A74, 0x8C8C94};
                                for (int k = 0; k < 10; ++k) {
                                    if (k % 5) ImGui::SameLine();
                                    ImGui::PushID(500 + k);
                                    const auto v = kPaint[k];
                                    ImGui::BeginDisabled(s.money < 30.0);
                                    if (ImGui::ColorButton("##paint", ImVec4(static_cast<float>(v >> 16 & 255) / 255.f, static_cast<float>(v >> 8 & 255) / 255.f, static_cast<float>(v & 255) / 255.f, 1.f), ImGuiColorEditFlags_NoTooltip, ImVec2(fs * 2.1f, fs * 2.1f))) {
                                        if (p.paint.size() <= static_cast<std::size_t>(houses.room)) p.paint.resize(static_cast<std::size_t>(houses.room) + 1, -1);
                                        p.paint[static_cast<std::size_t>(houses.room)] = v, s.money -= 30.0, s.dirty = true;
                                    }
                                    ImGui::EndDisabled();
                                    ImGui::PopID();
                                }
                            }
                            if (p.let) {
                                if (ImGui::Button(i18n::tr_lit("Dejar de alquilarla"), ImVec2(-1.f, fs * 2.f))) p.let = false, s.dirty = true;
                            } else {
                                std::snprintf(b, sizeof(b), "%s  +%s/24 min", i18n::tr_lit("Alquilarla a otros"), story_money(story_let_pays(p)).c_str());
                                ImGui::BeginDisabled(in || story_garage_count(static_cast<int>(i)) > 0);
                                if (ImGui::Button(b, ImVec2(-1.f, fs * 2.f))) p.let = true, s.dirty = true;
                                ImGui::EndDisabled();
                            }
                            const double worth = std::round(p.price * 0.75) - (owes ? std::ceil(owes->left) : 0.0);
                            std::snprintf(b, sizeof(b), "%s  %s", i18n::tr_lit("Vender"), story_money(worth).c_str());
                            ImGui::BeginDisabled(in || s.money + worth < 0.0 || story_garage_count(static_cast<int>(i)) > 0);
                            if (ImGui::Button(b, ImVec2(-1.f, fs * 2.f))) {
                                const std::string what = story_debt_home(p);
                                s.money += worth, p.mine = p.let = false, p.paint.clear(), s.dirty = true;
                                std::erase_if(s.debts, [&](const StoryDebt& q) { return q.what == what; });
                            }
                            ImGui::EndDisabled();
                        }
                        card_out();
                        ImGui::PopID();
                    }
                    if (!any) wrap(i18n::tr_lit("Buscando casas en las calles de cerca…"), true);
                    break;
                }
                case 5: { // food
                    if (!coop_walk_active) tinted(warn, i18n::tr_lit("Bajate del vehículo con F7 para pedir un viaje o comida."));
                    std::snprintf(b, sizeof(b), "%s %.0f %%", i18n::tr_lit("Comida"), static_cast<double>(s.hunger));
                    wrap(b, true);
                    bar(s.hunger * 0.01f, s.hunger < 20.f ? bad : good);
                    struct Meal { const char* name; double price; };
                    const Meal meals[3] = {{i18n::tr_lit("Empanadas"), 9.0}, {i18n::tr_lit("Hamburguesa"), 12.0}, {i18n::tr_lit("Pizza"), 14.0}};
                    for (const auto& m : meals) {
                        ImGui::BeginDisabled(s.money < m.price || !coop_walk_active || s.order != 0 || s.job != StoryJob::None);
                        if (row(m.name, m.name, story_money(m.price))) s.money -= m.price, s.order = 1, s.order_person = false, s.order_t = now + story_random(30.0, 70.0), s.dirty = true, s.app = 0;
                        ImGui::EndDisabled();
                    }
                    break;
                }
                case 6: { // rides
                    if (!coop_walk_active) tinted(warn, i18n::tr_lit("Bajate del vehículo con F7 para pedir un viaje o comida."));
                    int& seg = u.seg[6];
                    segments(seg, {i18n::tr_lit("En moto"), i18n::tr_lit("En auto"), i18n::tr_lit("En colectivo")});
                    if (seg == 2) { // which line to take (mod_transit)
                        auto& tr = transit;
                        if (tr.at == 0) {
                            search();
                            if (ImGui::Button(i18n::tr_lit("Elegir en el mapa"), ImVec2(-1.f, fs * 2.1f)) && coop_walk_active) {
                                ride.pick = [&](double wx, double wy, float wz, const std::string& name) { transit_to(wx, wy, wz, name), transit.leg = 0, story_phone_ask(6), phone_ui.seg[6] = 2; };
                                ride.map = true, ride.mx = walk.x, ride.my = walk.y, ride.zoom = 0.4f;
                                story_phone_set(false);
                                if (!coop_walk_cursor) coop_walk_cursor = true, glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL), walk.have_mouse = false;
                            }
                            struct Spot { double x, y, m; float z; std::string name; };
                            std::vector<Spot> all;
                            std::unordered_set<std::string> had;
                            transit_read();
                            if (tr.net)
                                for (const auto& q : tr.net->net.stops)
                                    if (q.has_pos && !q.name.empty() && wanted(q.name) && had.insert(q.name).second) all.push_back({q.x, q.y, std::hypot(q.x - tile_ox - x, q.y - tile_oy - y), q.z, q.name});
                            std::sort(all.begin(), all.end(), [](const Spot& a, const Spot& c) { return a.m < c.m; });
                            if (tr.reading.valid()) wrap(i18n::tr_lit("Leyendo los horarios…"), true);
                            for (std::size_t i = 0; i < all.size() && i < 60; ++i) {
                                ImGui::PushID(static_cast<int>(i));
                                if (row("##to", all[i].name, story_dist(all[i].m))) transit_to(all[i].x, all[i].y, all[i].z, all[i].name);
                                ImGui::PopID();
                            }
                            if (all.empty() && !tr.reading.valid()) wrap(i18n::tr_lit("No hay ningún lugar con ese nombre cerca."), true);
                            break;
                        }
                        wrap(std::string(i18n::tr_lit("Viaje a")) + ": " + tr.to);
                        if (tr.at == 1) wrap(i18n::tr_lit("Buscando cómo llegar…"), true);
                        const auto steps = [&](const omsi::trip::Option& o) {
                            for (const auto& l : o.legs) {
                                if (l.walk) wrap(std::string(i18n::tr_lit("Caminá")) + " " + story_dist(l.metres) + (l.exact ? "" : " " + std::string(i18n::tr_lit("(aprox.)"))) + (l.to.empty() ? std::string() : "  >  " + l.to), true);
                                else {
                                    wrap(std::string(i18n::tr_lit("Línea")) + " " + l.line + "  >  " + l.terminus);
                                    std::snprintf(b, sizeof(b), i18n::tr_lit("%d paradas"), l.stop_count);
                                    wrap(transit_clock(l.start_s) + " " + l.from + "  >  " + transit_clock(l.end_s) + " " + l.to + "  ·  " + b, true);
                                }
                            }
                        };
                        if (tr.at == 2) {
                            if (tr.answer.buses.empty()) wrap(i18n::tr_lit("Ninguna línea te deja ahí a esta hora."), true);
                            else if (tr.answer.walk_is_best) wrap(i18n::tr_lit("Caminando llegás antes."), true);
                            for (std::size_t i = 0; i <= tr.answer.buses.size(); ++i) {
                                const auto& o = i < tr.answer.buses.size() ? tr.answer.buses[i] : tr.answer.walk;
                                if (o.legs.empty()) continue;
                                ImGui::PushID(static_cast<int>(i));
                                card_in("##way");
                                std::snprintf(b, sizeof(b), "%s - %s   %d min", transit_clock(o.start_s).c_str(), transit_clock(o.end_s).c_str(), static_cast<int>((o.end_s - o.start_s) / 60.0 + 0.5));
                                wrap(b);
                                steps(o);
                                const bool go = main_button(i18n::tr_lit("Ir por acá"), coop_walk_active, deep);
                                card_out();
                                ImGui::PopID();
                                if (go) {
                                    transit_take(omsi::trip::Option(o));
                                    s.app = 0;
                                    break;
                                }
                            }
                        } else if (tr.at == 3) steps(tr.way);
                        if (ImGui::Button(tr.at == 3 ? i18n::tr_lit("Dejar de seguir el camino") : i18n::tr_lit("Otro lugar"), ImVec2(-1.f, fs * 2.f))) transit_stop();
                        break;
                    }
                    const bool moto = seg == 0;
                    search();
                    if (coop_walk_active && (!ride.at || ride.to.empty()) && ImGui::Button(i18n::tr_lit("Elegir en el mapa"), ImVec2(-1.f, fs * 2.1f)) && (ride.at || ride_call(moto, false, now))) {
                        ride.pick = nullptr, ride.map = true, ride.mx = walk.x, ride.my = walk.y;
                        story_phone_set(false);
                        if (!coop_walk_cursor) coop_walk_cursor = true, glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL), walk.have_mouse = false;
                    }
                    ImGui::BeginDisabled(!coop_walk_active || s.order != 0 || s.job != StoryJob::None || (ride.at && !ride.to.empty()));
                    struct Ride { double x, y, m; float z; std::string name; };
                    std::vector<Ride> all;
                    const auto add = [&](double tx, double ty, float tz, std::string name) {
                        if (wanted(name)) all.push_back({tx, ty, std::hypot(tx - x, ty - y), tz, std::move(name)});
                    };
                    if (s.on && s.line_at == 1) add(s.line.x - tile_ox + 2.0, s.line.y - tile_oy, s.line.z, std::string(i18n::tr_lit("El trabajo")) + ": " + s.line.pick.from);
                    if (s.on)
                        for (const auto& p : s.homes)
                            if (p.mine && p.map == s.map) add(p.x - tile_ox, p.y - tile_oy, p.z, i18n::tr_lit("Mi casa"));
                    const auto mine_at = [&](const OmsiBusInst& q) { add(q.x + 3.0, q.y, q.z, std::string(i18n::tr_lit("Mi vehículo")) + ": " + story_u8(std::filesystem::u8path(q.bus_file).stem())); };
                    for (const auto& q : parked_buses) mine_at(*q);
                    if (omsi_bus && coop_walk_active) mine_at(*omsi_bus);
                    const std::size_t fixed = all.size();
                    std::unordered_set<std::string> had;
                    for (const auto& st : people.stops)
                        if (!st.name.empty() && had.insert(st.name).second) add(st.s.x, st.s.y, static_cast<float>(st.s.z), st.name);
                    std::sort(all.begin() + static_cast<std::ptrdiff_t>(fixed), all.end(), [](const Ride& a, const Ride& c) { return a.m < c.m; });
                    for (std::size_t i = 0; i < all.size() && i < 60; ++i) {
                        const auto& q = all[i];
                        const double price = s.on ? std::round((3.0 + q.m * 0.0013 * 3.4) * (moto ? 0.7 : 1.15)) : 0.0;
                        ImGui::PushID(static_cast<int>(i));
                        ImGui::BeginDisabled((s.on && s.money < price) || q.m < 40.0);
                        if (row("##ride", q.name, s.on ? story_money(price) : std::string(), story_dist(q.m))) {
                            // (it comes and takes one there: mod_ride; paid on getting in)
                            if (ride.at || ride_call(moto, false, now)) ride_to(q.x + tile_ox, q.y + tile_oy, q.z, q.name, now);
                            s.app = 0;
                        }
                        ImGui::EndDisabled();
                        ImGui::PopID();
                    }
                    ImGui::EndDisabled();
                    if (all.empty()) wrap(i18n::tr_lit("No hay ningún lugar con ese nombre cerca."), true);
                    break;
                }
                case 7: { // the map: its places; another one
                    int& seg = u.seg[7];
                    segments(seg, {i18n::tr_lit("Lugares"), i18n::tr_lit("Cambiar de mapa")});
                    if (seg == 0) {
                        if (s.nav && ImGui::Button(i18n::tr_lit("Dejar de seguir el camino"), ImVec2(-1.f, fs * 2.f))) s.nav = false, story_shared.goal = false;
                        search();
                        struct Spot { StoryPlace p; const char* what; double m; };
                        std::vector<Spot> all;
                        if (s.on) {
                            for (const auto& p : s.homes)
                                if (p.map == s.map && p.mine) all.push_back({p, i18n::tr_lit("Mi casa"), 0.0});
                            for (const auto& p : s.pumps)
                                if (p.map == s.map) all.push_back({p, i18n::tr_lit("Estación de servicio"), 0.0});
                        }
                        std::unordered_set<std::string> had;
                        for (const auto& st : people.stops)
                            if (!st.name.empty() && had.insert(st.name).second) all.push_back({{s.map, st.name, st.s.x + tile_ox, st.s.y + tile_oy, static_cast<float>(st.s.z)}, i18n::tr_lit("Parada"), 0.0});
                        for (auto& q : all) q.m = dist_to(q.p.x, q.p.y);
                        std::sort(all.begin(), all.end(), [](const Spot& a, const Spot& c) { return a.m < c.m; });
                        int n = 0;
                        for (const auto& q : all) {
                            if (!wanted(q.p.name + " " + q.what)) continue;
                            if (++n > 60) break;
                            ImGui::PushID(n);
                            if (row("##spot", q.p.name, story_dist(q.m), q.what)) story_go_to(q.p, q.p.name), story_note(std::string(i18n::tr_lit("Cómo llegar")) + ": " + q.p.name);
                            ImGui::PopID();
                        }
                        if (!n) wrap(i18n::tr_lit("No hay ningún lugar con ese nombre cerca."), true);
                        break;
                    }
                    if (!u.maps_asked) {
                        u.maps_asked = true;
                        u.maps_scan = std::async(std::launch::async, [root = cfg.omsi_root] { return omsi::map::list_omsi_maps(root); });
                    }
                    if (u.maps_scan.valid() && u.maps_scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) u.maps = u.maps_scan.get();
                    if (u.maps_scan.valid()) wrap(i18n::tr_lit("Buscando los mapas…"), true);
                    wrap(i18n::tr_lit("Se guarda la partida y se abre el otro mapa. Si editaste algo sin guardar, antes te pregunta."), true);
                    search();
                    for (const auto& m : u.maps) {
                        if (!wanted(m.friendly + " " + m.folder)) continue;
                        const bool here = story_same(m.folder, s.map);
                        std::snprintf(b, sizeof(b), i18n::tr_lit("%d zonas"), m.tiles);
                        ImGui::BeginDisabled(here || !slow || pending_bus_spawn);
                        if (row(m.folder.c_str(), m.friendly, here ? std::string(i18n::tr_lit("acá")) : std::string(b), {}, !here, here)) {
                            if (s.on) story_save();
                            story_phone_set(false);
                            ui::map_hub::request_open_map(m.dir / "global.cfg");
                        }
                        ImGui::EndDisabled();
                    }
                    break;
                }
                case 8: { // the games
                    static char s_name[48] = {};
                    static bool s_begun = false;
                    if (!s_begun) s_begun = true, std::snprintf(s_name, sizeof(s_name), "%s", s.slot.c_str());
                    const bool free = s.line_at == 0 && (s.job == StoryJob::None || s.job == StoryJob::Offer);
                    wrap(i18n::tr_lit("El progreso se guarda solo todo el tiempo, con copias de seguridad. Con un nombre podés tener varias partidas."), true);
                    ImGui::SetNextItemWidth(-1.f);
                    ImGui::InputTextWithHint("##name", i18n::tr_lit("Nombre de la partida"), s_name, sizeof(s_name));
                    if (main_button(i18n::tr_lit("Guardar la partida"), true, deep)) story_save_slot(s_name);
                    head(i18n::tr_lit("Partidas guardadas"));
                    static std::vector<std::filesystem::path> s_files;
                    static double s_read = -10.0;
                    if (real - s_read > 2.0) {
                        s_read = real;
                        s_files.clear();
                        std::error_code ec;
                        for (std::filesystem::directory_iterator d(story_slots(), ec), end; !ec && d != end; d.increment(ec))
                            if (d->path().extension() == L".txt") s_files.push_back(d->path());
                    }
                    ImGui::BeginDisabled(!free);
                    for (const auto& f : s_files) {
                        const std::string n = story_u8(f.stem());
                        if (row(n.c_str(), n, i18n::tr_lit("Cargar"), {}, true, n == s.slot)) story_load_slot(f), std::snprintf(s_name, sizeof(s_name), "%s", n.c_str());
                    }
                    if (s_files.empty()) wrap("-", true);
                    head(i18n::tr_lit("Partida nueva"));
                    static double s_sure = -10.0;
                    const bool sure = real - s_sure < 5.0;
                    wrap(s.slot.empty() ? i18n::tr_lit("Ojo: la partida de ahora no tiene nombre y se pierde. Guardala antes con un nombre.") : i18n::tr_lit("La partida de ahora queda guardada con su nombre."), true);
                    if (main_button(sure ? i18n::tr_lit("Tocá otra vez para empezar de cero") : i18n::tr_lit("Empezar de cero"), true, IM_COL32(206, 58, 52, 255))) {
                        if (sure) story_new(), s_sure = -10.0, s_name[0] = 0;
                        else s_sure = real;
                    }
                    ImGui::EndDisabled();
                    if (!free) wrap(i18n::tr_lit("Primero terminá el trabajo que tenés."), true);
                    break;
                }
                case 9: { // the profile
                    card_in("##level");
                    std::snprintf(b, sizeof(b), "%s %d   (%d/400)", i18n::tr_lit("Nivel"), story_level(), s.xp % 400);
                    wrap(b);
                    bar(static_cast<float>(s.xp % 400) / 400.f, accent);
                    std::snprintf(b, sizeof(b), "%s %d     %s %d", i18n::tr_lit("Trabajos:"), s.jobs, i18n::tr_lit("Choques:"), s.crashes);
                    wrap(b, true);
                    const int lvl = story_level();
                    wrap(lvl < 3   ? i18n::tr_lit("En el nivel 3 podés comprar furgonetas.")
                         : lvl < 5 ? i18n::tr_lit("En el nivel 5 podés comprar tu propio colectivo.")
                                   : i18n::tr_lit("Cada nivel te deja alquilar vehículos mejores."),
                         true);
                    card_out();
                    head(i18n::tr_lit("Metas de hoy"));
                    card_in("##goals");
                    for (int i = 0; i < 3; ++i) {
                        double need, have, gives;
                        const char* t = story_meta(i, need, have, gives);
                        const bool done = (s.m_mask >> i & 1) != 0;
                        std::snprintf(b, sizeof(b), "%s  %.0f/%.0f", t, (std::min)(have, need), need);
                        wrap(b);
                        bar(static_cast<float>(have / need), done ? good : accent);
                        tinted(done ? good : faint, done ? std::string(i18n::tr_lit("Cumplida")) : std::string(i18n::tr_lit("Premio")) + ": " + story_money(gives));
                    }
                    card_out();
                    if (s.chain > 1) {
                        std::snprintf(b, sizeof(b), i18n::tr_lit("Racha: %d trabajos seguidos bien hechos."), s.chain);
                        tinted(good, b);
                    }
                    card_in("##kind");
                    std::snprintf(b, sizeof(b), "%s  %.0f/100", i18n::tr_lit("Amabilidad"), static_cast<double>(s.kind));
                    wrap(b);
                    bar(s.kind * 0.01f, accent);
                    wrap(i18n::tr_lit("Sube al dejar pasar a la gente y ayudarla. Da más propinas y más ofertas de colectivos."), true);
                    card_out();
                    for (int c : {3, 0, 1, 2, 4, 5}) {
                        const auto& q = s.cat[c];
                        const int t = story_tier(c), next[4] = {250, 900, 2200, 2200};
                        const double mean = q.jobs ? q.stars / q.jobs : 0.0, needs[4] = {3.2, 4.0, 4.4, 4.4};
                        head(c == 3 ? i18n::tr_lit("Chofer de colectivo") : story_cat_name(c));
                        ImGui::PushID(c);
                        card_in("##cat");
                        stars(mean);
                        std::snprintf(b, sizeof(b), "%.1f   %s", mean, story_tier_name(t));
                        wrap(b);
                        bar(static_cast<float>(q.xp) / static_cast<float>(next[t]), accent);
                        std::snprintf(b, sizeof(b), "%s %d     %s x%.2f", i18n::tr_lit("Trabajos:"), q.jobs, i18n::tr_lit("Pago"), kStoryPay[t]);
                        wrap(b, true);
                        if (t < 3) {
                            std::snprintf(b, sizeof(b), i18n::tr_lit("Para subir a %s: %d puntos y %.1f estrellas."), story_tier_name(t + 1), next[t], needs[t]);
                            wrap(b, true);
                        }
                        card_out();
                        ImGui::PopID();
                    }
                    if (!s.clients.empty()) {
                        head(i18n::tr_lit("Clientes que te conocen"));
                        card_in("##clients");
                        for (const auto& c : s.clients) {
                            wrap(c.name + "  ·  " + story_trait_name(c.trait));
                            bar(c.mood, c.mood > 0.7f ? good : c.mood < 0.4f ? bad : accent);
                        }
                        card_out();
                    }
                    break;
                }
                case 11: { // the settings
                    auto& st = panel.imgui_state();
                    head(i18n::tr_lit("El juego"));
                    card_in("##quick");
                    wrap(i18n::tr_lit("Hora"));
                    int m = static_cast<int>(st.sim_hour * 60.f + 0.5f) % 1440;
                    std::snprintf(b, sizeof(b), "%02d:%02d", m / 60, m % 60);
                    ImGui::BeginDisabled(duty.active || s.line_at != 0);
                    ImGui::SetNextItemWidth(-1.f);
                    if (ImGui::SliderInt("##hour", &m, 0, 1439, b)) st.sim_hour = static_cast<float>(m) / 60.f;
                    ImGui::EndDisabled();
                    wrap(i18n::tr_lit("Clima"));
                    const char* sky[6] = {i18n::tr_lit("Despejado"), i18n::tr_lit("Algo nublado"), i18n::tr_lit("Lluvia"), i18n::tr_lit("Nieve"), i18n::tr_lit("Niebla"), i18n::tr_lit("Tormenta")};
                    const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
                    for (int i = 0; i < 6; ++i) {
                        if (i % 2) ImGui::SameLine();
                        if (i == st.weather_id) ImGui::PushStyleColor(ImGuiCol_Button, deep), ImGui::PushStyleColor(ImGuiCol_Text, white);
                        const bool was_on = i == st.weather_id;
                        if (ImGui::Button(sky[i], ImVec2(bw, 0.f))) st.weather_id = i;
                        if (was_on) ImGui::PopStyleColor(2);
                    }
                    card_out();
                    toggle(i18n::tr_lit("Que corra la hora"), st.time_running);
                    toggle(i18n::tr_lit("Tránsito"), st.ai_traffic_on);
                    if (st.ai_traffic_on) {
                        ImGui::SetNextItemWidth(-1.f);
                        ImGui::SliderInt("##cars", &st.ai_traffic_cars, 5, 400, i18n::tr_lit("%d autos"), ImGuiSliderFlags_AlwaysClamp);
                    }
                    if (toggle(i18n::tr_lit("Minimapa"), st.gfx.minimap)) save_ui_settings_soon();
                    if (st.gfx.minimap) {
                        wrap(i18n::tr_lit("Lugar del minimapa (con el cursor también se arrastra)"), true);
                        const char* spot[6] = {i18n::tr_lit("Arriba a la izquierda"), i18n::tr_lit("Arriba a la derecha"), i18n::tr_lit("Al medio a la izquierda"), i18n::tr_lit("Al medio a la derecha"),
                                               i18n::tr_lit("Abajo a la izquierda"), i18n::tr_lit("Abajo a la derecha")};
                        for (int i = 0; i < 6; ++i) {
                            if (i % 2) ImGui::SameLine();
                            ImGui::PushID(700 + i);
                            if (ImGui::Button(spot[i], ImVec2(bw, 0.f))) st.gfx.minimap_x = i % 2 ? 0.985f : 0.015f, st.gfx.minimap_y = i < 2 ? 0.03f : i < 4 ? 0.5f : 0.94f, save_ui_settings_soon();
                            ImGui::PopID();
                        }
                        ImGui::SetNextItemWidth(-1.f);
                        ImGui::SliderFloat("##mini", &st.gfx.minimap_px, 160.f, 480.f, i18n::tr_lit("Tamaño: %.0f"), ImGuiSliderFlags_AlwaysClamp);
                        if (ImGui::IsItemDeactivatedAfterEdit()) save_ui_settings_soon();
                    }
#ifdef OO_BODY_API
                    if (const int n = people.sim ? oo_people_humans(people.sim) : 0; n > 0) { // who one is, among the map's people
                        int who = (std::min)(player_body.human, n - 1);
                        ImGui::SetNextItemWidth(-1.f);
                        if (ImGui::SliderInt("##who", &who, -1, n - 1, who < 0 ? i18n::tr_lit("Tu persona: al azar") : i18n::tr_lit("Tu persona: %d"), ImGuiSliderFlags_AlwaysClamp)) player_body.human = who;
                        if (ImGui::IsItemDeactivatedAfterEdit()) phone_save();
                    }
#endif
                    if (play_shared.on && toggle(i18n::tr_lit("Jugar la historia"), s.on)) {
                        s.dirty = true;
                        story_save();
                        if (!s.on && play_shared.mode == 2) play_go(0);
                    }
                    if (row("##more", i18n::tr_lit("Más opciones"), "")) st.options_editor_open = true, story_phone_set(false);
                    head(i18n::tr_lit("El celular"));
                    int& theme = u.theme;
                    if (segments(theme, {i18n::tr_lit("Según la hora"), i18n::tr_lit("Claro"), i18n::tr_lit("Oscuro")})) phone_save();
                    {
                        const float rw = ImGui::GetContentRegionAvail().x, each_w = rw / 6.f, sd = each_w * 0.8f;
                        const ImVec2 p = ImGui::GetCursorScreenPos();
                        for (int i = 0; i < 6; ++i) {
                            const ImVec2 q(p.x + each_w * static_cast<float>(i) + (each_w - sd) * 0.5f, p.y);
                            ImDrawList* d = ImGui::GetWindowDrawList();
                            grad(d, q, ImVec2(q.x + sd, q.y + sd * 1.5f), kWalls[i][0], kWalls[i][1], fs * 0.5f);
                            if (i == u.wall) d->AddRect(ImVec2(q.x - 2.f, q.y - 2.f), ImVec2(q.x + sd + 2.f, q.y + sd * 1.5f + 2.f), fade(accent, ImGui::GetStyle().Alpha), fs * 0.6f, 0, 2.5f);
                            ImGui::PushID(i);
                            if (hit("##wall", q, ImVec2(sd, sd * 1.5f), fs * 0.5f)) u.wall = i, phone_save();
                            ImGui::PopID();
                        }
                    }
                    wrap(i18n::tr_lit("Volumen del celular"));
                    ImGui::SetNextItemWidth(-1.f);
                    ImGui::SliderInt("##vol", &u.volume, 0, 100, "%d %%", ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::IsItemDeactivatedAfterEdit()) phone_save(), phone_sound(Cue::PhoneNotice);
                    if (toggle(i18n::tr_lit("Sonido de las teclas"), u.keys)) phone_save();
                    if (toggle(i18n::tr_lit("Mostrar avisos"), u.notices)) phone_save();
                    break;
                }
                case 12: { // the notices
                    story_unread = 0;
                    if (story_log.empty()) wrap(i18n::tr_lit("No hay avisos."), true);
                    else if (ImGui::Button(i18n::tr_lit("Borrar todos"), ImVec2(-1.f, fs * 2.f))) story_log.clear();
                    int i = 0;
                    for (const auto& [t, tone] : story_log) {
                        ImGui::PushID(++i);
                        card_in("##note");
                        tinted(tone == 1 ? good : tone == 2 ? bad : ink, t);
                        card_out();
                        ImGui::PopID();
                    }
                    break;
                }
                case 20: online_page({fs, ink, faint, card, soft, accent, bad, plain, strong}); break;
                case 15: { // the breakdown truck
                    card_in("##tow");
                    banner(story_car_photo(tow_file));
                    wrap(i18n::tr_lit("Manejá una grúa: te llaman, vas hasta el auto que quedó en la calle, lo enganchás y lo llevás al taller."));
                    wrap(i18n::tr_lit("Pará adelante del auto con la cola hacia su trompa: el cable lo arrima y lo levanta. Cuanto más lejos, más paga; los golpes descuentan."), true);
                    if (s.on) {
                        std::snprintf(b, sizeof(b), "%s x%.2f   %s", i18n::tr_lit("Pago"), kStoryPay[story_tier(5)], story_tier_name(story_tier(5)));
                        wrap(b, true);
                    }
                    card_out();
                    if (tow.at == 1 || tow.at == 2) {
                        if (main_button(i18n::tr_lit("Terminar el turno"), tow.at == 2, IM_COL32(196, 58, 48, 255))) tow_end(now);
                    } else {
                        const char* why = tow_why(driving);
                        if (main_button(i18n::tr_lit("Pedir la grúa"), !why && !pending_bus_spawn, deep)) {
                            tow_begin(now);
                            story_phone_set(false);
                        }
                        if (why) wrap(why, true);
                    }
                    break;
                }
                case 14: { // the refuse lorry
                    card_in("##refuse");
                    banner(story_job_photo(4, 0));
                    wrap(i18n::tr_lit("Manejá un camión recolector y vaciá los tachos y contenedores de la calle."));
                    wrap(i18n::tr_lit("También hay bolsas sueltas: agarralas y lanzalas adentro del camión. De más lejos y seguidas, pagan más."), true);
                    if (s.on) {
                        std::snprintf(b, sizeof(b), "%s x%.2f   %s", i18n::tr_lit("Pago"), kStoryPay[story_tier(4)], story_tier_name(story_tier(4)));
                        wrap(b, true);
                    }
                    card_out();
                    head(i18n::tr_lit("Qué camión"));
                    int which = refuse.side ? 1 : 0;
                    ImGui::BeginDisabled(refuse.at != 0);
                    segments(which, {i18n::tr_lit("Carga trasera"), i18n::tr_lit("Carga lateral")});
                    ImGui::EndDisabled();
                    if (!refuse.at) refuse.side = which == 1;
                    if (refuse.side) wrap(i18n::tr_lit("Para los contenedores grandes: parás con uno al costado derecho y el brazo hace el resto. Vas solo, sin bajarte."), true);
                    if (!refuse.side) head(i18n::tr_lit("Quién lleva los tachos"));
                    int who = refuse.by_hand ? 1 : 0;
                    if (!refuse.side) segments(who, {i18n::tr_lit("Compañeros"), i18n::tr_lit("Yo")});
                    if ((who == 1) != refuse.by_hand) refuse.by_hand = who == 1, refuse.crew_t = now;
                    if (!refuse.side) wrap(refuse.by_hand ? i18n::tr_lit("Parás, te bajás y los empujás vos hasta el camión.") : i18n::tr_lit("Vos manejás. Van en el estribo y se bajan cuando parás."), true);
                    if (!refuse.side && refuse.by_hand) {
                        head(i18n::tr_lit("Quién maneja"));
                        int wheel = refuse.driven ? 1 : 0;
                        segments(wheel, {i18n::tr_lit("Yo"), i18n::tr_lit("Un compañero")});
                        refuse.driven = wheel == 1;
                        if (refuse.driven) wrap(i18n::tr_lit("Vas en el estribo de atrás: el camión te lleva de tacho en tacho y vos los traés."), true);
                    } else if (!refuse.at) refuse.driven = false;
                    if (refuse.at == 1 || refuse.at == 2) {
                        if (main_button(i18n::tr_lit("Terminar el recorrido"), refuse.at == 2, IM_COL32(196, 58, 48, 255))) refuse_end(now, refuse.bins < refuse.goal / 2);
                    } else {
                        const char* why = refuse_why(driving);
                        if (main_button(i18n::tr_lit("Pedir el camión"), !why && !pending_bus_spawn, deep)) {
                            refuse_begin(now);
                            story_phone_set(false);
                        }
                        if (why) wrap(why, true);
                    }
                    break;
                }
                case 13: { // how to play
                    const char* t[4] = {i18n::tr_lit("A pie"), i18n::tr_lit("Coche propio"), i18n::tr_lit("Trabajo"), i18n::tr_lit("Línea de colectivo")};
                    const char* more[4] = {i18n::tr_lit("Caminar por la ciudad y pedir viajes"), i18n::tr_lit("Manejar libre, sin apuro"), i18n::tr_lit("Pasajeros, comida y paquetes por plata"), i18n::tr_lit("Un recorrido con sus paradas y su horario")};
                    ImGui::BeginDisabled(!slow || pending_bus_spawn);
                    for (int i = 0; i < 4; ++i)
                        if (row(t[i], t[i], "", more[i], true, i == play_shared.mode)) s.app = 0, play_go(i);
                    ImGui::EndDisabled();
                    if (!slow) wrap(i18n::tr_lit("Frená para cambiar de modo."), true);
                    head("");
                    if (row("##editor", i18n::tr_lit("Volver al editor"), "")) play_to_editor();
                    break;
                }
                default: break;
                }
                ImGui::Dummy(ImVec2(1.f, fs * 0.6f));
                // (a finger drags the page)
                if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6.f) && !ImGui::IsAnyItemActive()) ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
            }
            ImGui::EndChild();
            ImGui::EndDisabled();
            ImGui::PopStyleVar(3);
            if (back) {
                if (s.app == 2 && u.step > 0) --u.step, u.find[0] = 0, phone_sound(Cue::PhoneSlide, 0.95f);
                else s.app = 0;
            }
        }

        // --- over everything: the status line, the bar at the bottom, a notice
        {
            const ImU32 on = u.k > 0.5f ? ink : white;
            std::snprintf(b, sizeof(b), "%02d:%02d", hour, minute);
            put(dl, strong, fs * 0.95f, ImVec2(sa.x + fs * 1.7f, sa.y + fs * 0.62f), fs * 4.f, on, b);
            const float pw = sw * 0.27f, px = sa.x + (sw - pw) * 0.5f;
            dl->AddRectFilled(ImVec2(px, sa.y + fs * 0.6f), ImVec2(px + pw, sa.y + fs * 1.75f), IM_COL32(6, 6, 8, 255), fs * 0.6f);
            dl->AddCircleFilled(ImVec2(px + pw - fs * 0.6f, sa.y + fs * 1.17f), fs * 0.2f, IM_COL32(34, 40, 66, 255));
            const float r = sb.x - fs * 1.6f, yb = sa.y + fs * 1.55f;
            for (int i = 0; i < 4; ++i) dl->AddRectFilled(ImVec2(r - fs * 4.f + static_cast<float>(i) * fs * 0.32f, yb - fs * (0.25f + 0.16f * static_cast<float>(i))), ImVec2(r - fs * 3.8f + static_cast<float>(i) * fs * 0.32f, yb), on, 1.f);
            dl->AddRect(ImVec2(r - fs * 1.7f, yb - fs * 0.78f), ImVec2(r - fs * 0.15f, yb), on, fs * 0.22f, 0, 1.4f);
            const float level = s.on ? (std::max)(0.08f, s.energy * 0.01f) : 0.9f; // (the player's strength is its battery)
            dl->AddRectFilled(ImVec2(r - fs * 1.6f, yb - fs * 0.68f), ImVec2(r - fs * 1.6f + fs * 1.35f * level, yb - fs * 0.1f), level < 0.22f ? IM_COL32(232, 56, 52, 255) : on, fs * 0.12f);
            const float hw = sw * 0.36f;
            if (hit("##home", ImVec2(sa.x + (sw - hw) * 0.5f, sb.y - fs * 1.25f), ImVec2(hw, fs), fs * 0.5f)) s.app ? void(s.app = 0) : story_phone_set(false);
            if (ImGui::IsItemHovered() && !s.app) ImGui::SetTooltip("%s", i18n::tr_lit("Guardar el celular"));
            dl->AddRectFilled(ImVec2(sa.x + (sw - hw) * 0.5f, sb.y - fs * 0.62f), ImVec2(sa.x + (sw + hw) * 0.5f, sb.y - fs * 0.36f), on, fs * 0.13f);
        }
        if (u.shown != 12)
            for (auto it = story_notes.rbegin(); it != story_notes.rend(); ++it) {
                const double age = now - it->t;
                if (it->id || !u.notices) continue;
                if (age > 4.5) break;
                const float in = ease(static_cast<float>((std::min)(1.0, (std::min)(age / 0.25, (4.5 - age) / 0.3))));
                ImDrawList* fg = ImGui::GetForegroundDrawList();
                const float bw = sw - fs * 1.2f, tw = bw - fs * 3.f;
                const ImVec2 ts = plain->CalcTextSizeA(fs * 0.88f, FLT_MAX, tw, it->text.c_str());
                const ImVec2 p(sa.x + fs * 0.6f, sa.y + fs * 0.6f - (1.f - in) * fs * 1.5f);
                fg->AddRectFilled(p, ImVec2(p.x + bw, p.y + ts.y + fs * 1.4f), fade(dark ? IM_COL32(48, 51, 61, 250) : IM_COL32(252, 252, 254, 250), in), fs * 1.1f);
                fg->AddCircleFilled(ImVec2(p.x + fs * 1.2f, p.y + ts.y * 0.5f + fs * 0.7f), fs * 0.4f, fade(it->tone == 1 ? good : it->tone == 2 ? bad : accent, in));
                fg->AddText(plain, fs * 0.88f, ImVec2(p.x + fs * 2.2f, p.y + fs * 0.7f), fade(ink, in), it->text.c_str(), nullptr, tw);
                break;
            }
        // a touch is heard: whatever of it was pressed just now
        if (const ImGuiContext& g = *ImGui::GetCurrentContext(); g.ActiveId != u.active) {
            u.active = g.ActiveId;
            if (g.ActiveId && g.ActiveIdWindow && g.ActiveIdWindow->RootWindow == me && g.ActiveId != g.ActiveIdWindow->MoveId) phone_sound(Cue::PhoneTap, static_cast<float>(story_random(0.97, 1.03)));
        }
        // back: Backspace, the pad's B
        if (keys && !io.WantTextInput && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && (ImGui::IsKeyPressed(ImGuiKey_Backspace, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))) {
            if (s.app == 2 && u.step > 0) --u.step;
            else if (s.app) s.app = 0;
            else story_phone_set(false);
        }
        finish();
    };

    // The menu's window: the story on or off, and how it goes
    auto story_window = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        (void)now;
        bool& open = omsi::duty::story_open();
        if (!open) return;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + 60.f), ImGuiCond_Appearing, ImVec2(0.5f, 0.f));
        ImGui::SetNextWindowSize(ImVec2(520.f, 0.f), ImGuiCond_Appearing);
        if (ImGui::Begin((std::string(i18n::tr_lit("Historia")) + "###story").c_str(), &open)) {
            if (ImGui::Checkbox(i18n::tr_lit("Jugar la historia"), &s.on)) s.dirty = true, story_save();
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextUnformatted(i18n::tr_lit("Trabajás de chofer: llevás gente, comida o paquetes, o hacés recorridos de línea. Empezás con una casa y un poco "
                                                "de plata, alquilás un vehículo viejo y con lo que ganás comprás los tuyos. Cuidás el hambre, la energía y el sueño."));
            if (s.on) {
                ImGui::Separator();
                ImGui::Text("%s     %s %d     %s %d", story_money(s.money).c_str(), i18n::tr_lit("Nivel"), story_level(), i18n::tr_lit("Trabajos:"), s.jobs);
                ImGui::TextUnformatted(i18n::tr_lit("Todo se hace con el celular: Ctrl+T, manejando o a pie (F7)."));
                ImGui::BeginDisabled(!bus_drive_active && !coop_walk_active);
                if (ImGui::Button(i18n::tr_lit("Abrir el celular"))) story_phone_set(true), open = false;
                ImGui::EndDisabled();
            }
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
    };
