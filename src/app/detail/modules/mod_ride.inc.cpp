    // (included by mod_story.inc.cpp, after mod_tow and before mod_phone.) A ride: asked for in the phone, or a taxi called with E
    // held. The car comes along the streets by itself, waits at the kerb, takes the player along as a passenger and goes its way.
    // It is a vehicle like the player's own, with the AI at the wheel (ai_trip.place, as the collection lorry when it is driven);
    // the passenger sits by walk_ride. The way can be skipped, for more money.
    struct RideJob {
        int at = 0; // 1 the car is asked for, 2 it comes, 3 it waits, 4 on board, 5 it goes off, 6 on board and no place said yet
        bool moto = false, taxi = false;
        const void* car = nullptr;
        double t = 0.0, look_t = 0.0, still_t = 0.0;
        double to_x = 0.0, to_y = 0.0; // in the world
        float to_z = 0.f;
        std::string to, file;
        double price = 0.0;
        float seat[3] = {};   // the passenger's feet, in the car's frame
        double hail = -1.0;   // E held since
        bool e_was = false, map = false;
        // the map: its middle and how much it shows
        float mx = 0.f, my = 0.f, zoom = 0.4f;
        std::function<void(double, double, float, const std::string&)> pick; // the map asked for by something else (mod_transit)
    } ride;
    auto ride_car = [&]() -> OmsiBusInst* {
        if (!ride.car) return nullptr;
        if (omsi_bus && omsi_bus.get() == ride.car) return omsi_bus.get();
        for (auto& q : parked_buses)
            if (q.get() == ride.car) return q.get();
        return nullptr;
    };
    auto ride_file = [&](bool moto, bool taxi) -> std::string {
        std::error_code ec;
        const auto have = [&](const std::string& f) { return std::filesystem::exists(cfg.omsi_root / std::filesystem::u8path(f), ec); };
        if (moto) {
            for (const auto& c : story.cars)
                if (c.kind == 1) return c.file;
            return {};
        }
        static const char* kCars[] = {"sedan_a", "sedan_c", "hatch_a", "sedan_e", "suv_a", "sedan_g"};
        std::string f = std::string("Vehicles\\Feditor_Coches\\") + (taxi ? "taxi_a" : kCars[static_cast<std::size_t>(story_random(0.0, 5.99))]) + ".ovh";
        if (have(f)) return f;
        for (const auto& c : story.cars)
            if (c.kind == 2) return c.file;
        return {};
    };
    const auto ride_price = [&](double m, bool moto) { return story.on ? std::round((3.0 + m * 0.0013 * 3.4) * (moto ? 0.7 : 1.15)) : 0.0; };
    auto ride_gone = [&]() {
        if (auto* b = ride_car()) {
            if (b == omsi_bus.get()) ai_trip = AiTrip{}, ai_trip_on_flag = false, ai_drive = AiDrive{}, autopilot = BusAutopilot{}, despawn_omsi_bus();
            else
                for (std::size_t i = 0; i < parked_buses.size(); ++i)
                    if (parked_buses[i].get() == b) {
                        bus_release(*parked_buses[i]);
                        parked_buses.erase(parked_buses.begin() + static_cast<std::ptrdiff_t>(i));
                        break;
                    }
        }
        if (ride.at == 4 || ride.at == 6) walk_ride = nullptr;
        ride = {};
        play_shared.riding = false;
    };
    // The car to a place, by the streets that are there (looked for again as more of them come). False: no way from where it is
    auto ride_send = [&](OmsiBusInst& b, float x, float y, float z) {
        ai_trip = AiTrip{}, ai_drive = AiDrive{};
        ai_trip.on = ai_trip.place = true, ai_trip.at = {x, y, z}, ai_trip.past = 0;
        ai_trip.stops.emplace_back();
        autopilot = BusAutopilot{}, autopilot.on = autopilot.ai = true, autopilot.t = 100.f;
        return trip_route(b);
    };
    const auto ride_stop = [&] { ai_trip.place = ai_trip.on = true, ai_trip.hold = 1e9f; }; // (on its brake)
    auto ride_call = [&](bool moto, bool taxi, double now) -> bool {
        namespace i18n = omsi::ui::i18n;
        if (ride.at || pending_bus_spawn || refuse.at || tow.at || !coop_walk_active) return false;
        const std::string f = ride_file(moto, taxi);
        float p[4];
        if (f.empty()) return story_note(moto ? i18n::tr_lit("No hay ninguna moto instalada en tu OMSI.") : i18n::tr_lit("Hace falta el pack de vehículos."), 2), false;
        if (!story_place(walk.x, walk.y, 90.f, taxi ? 170.f : 260.f, true, p)) return story_note(i18n::tr_lit("No hay una calle cerca por donde pueda venir."), 2), false;
        ride = {};
        ride.at = 1, ride.moto = moto, ride.taxi = taxi, ride.file = f, ride.t = now;
        ride.car = omsi_bus.get(); // (until it is there: the one before it)
        bus_spawn_at = std::array<float, 3>{p[0], p[1], p[3]};
        bus_spawn_keep_next = omsi_bus != nullptr;
        request_spawn_omsi_bus(story_u8(cfg.omsi_root / std::filesystem::u8path(f)));
        play_shared.riding = true;
        story_note(taxi ? i18n::tr_lit("El taxi te vio y viene.") : i18n::tr_lit("Tu viaje viene en camino"));
        log::info("ride: " + f + " asked for");
        return true;
    };
    auto ride_to = [&](double wx, double wy, float z, const std::string& name, double now) {
        ride.to_x = wx, ride.to_y = wy, ride.to_z = z, ride.to = name, ride.map = false;
        ride.price = ride_price(std::hypot(wx - tile_ox - walk.x, wy - tile_oy - walk.y), ride.moto);
        ride.look_t = now;
    };
    auto ride_go = [&](double now) { // (on board, and the place is known)
        namespace i18n = omsi::ui::i18n;
        auto* b = ride_car();
        if (!b) return;
        if (story.on) {
            if (story.money < ride.price) {
                story_note(i18n::tr_lit("No te alcanza la plata para ese viaje."), 2);
                ride.to.clear(), ride.at = 6;
                return;
            }
            story.money -= ride.price, story.dirty = true;
        }
        if (!ride_send(*b, static_cast<float>(ride.to_x - tile_ox), static_cast<float>(ride.to_y - tile_oy), ride.to_z)) log::info("ride: no whole way yet, as far as the streets are");
        ride.at = 4, ride.t = now, ride.still_t = now;
    };
    auto ride_board = [&](double now) {
        auto* b = ride_car();
        if (!b) return;
        const auto& cams = b->doc.driver_cameras;
        const auto i = static_cast<std::size_t>((std::max)(0, b->doc.std_driver_camera_index));
        if (ride.moto) ride.seat[0] = 0.f, ride.seat[1] = -0.35f, ride.seat[2] = 0.1f;
        else if (i < cams.size()) ride.seat[0] = -cams[i].pos_x, ride.seat[1] = cams[i].pos_y, ride.seat[2] = cams[i].pos_z - 1.62f;
        else ride.seat[0] = 0.37f, ride.seat[1] = 0.1f, ride.seat[2] = -0.5f;
        if (!ride.moto && std::fabs(ride.seat[0]) < 0.15f) ride.seat[0] = 0.37f;
        walk.yaw = b->heading_deg / 57.29578f, walk.pitch = -0.05f;
        walk_ride = [&](float p[3], float& h) {
            auto* q = ride_car();
            if (!q || (ride.at != 4 && ride.at != 6)) return false;
            const auto m = refuse_frame_of(*q);
            const auto at = refuse_out(m, ride.seat[0], ride.seat[1], ride.seat[2]);
            p[0] = at.x, p[1] = at.y, p[2] = at.z, h = std::atan2(m._21, m._22);
            return true;
        };
        if (ride.to.empty()) ride.at = 6, ride.t = now, story_phone_ask(6);
        else ride_go(now);
    };
    auto ride_off = [&](double now) { // out of it, on the kerb's side; the car goes on by itself
        auto* b = ride_car();
        walk_ride = nullptr;
        if (!b) return ride_gone();
        const float h = b->heading_deg / 57.29578f, side = b->doc.bbox_half_x + 0.8f;
        walk.x = b->x + std::cos(h) * side, walk.y = b->y - std::sin(h) * side, walk.z = coop_ground(walk.x, walk.y, b->z + 2.f);
        ride.at = 5, ride.t = now;
        play_shared.riding = false;
        ai_trip = AiTrip{}, ai_trip_on_flag = false;
        if (b == omsi_bus.get() && ai_start(*b)) autopilot = BusAutopilot{}, autopilot.on = autopilot.ai = true, autopilot.t = 100.f;
    };
    auto ride_arrive = [&](double now) { // also at once, for more: the clock goes on by what it takes
        namespace i18n = omsi::ui::i18n;
        story_note(std::string(i18n::tr_lit("Llegaste")) + ": " + ride.to, 1);
        story.line_moved = story.line_at == 1;
        log::info("ride: there after " + std::to_string(static_cast<int>(now - ride.t)) + " s");
        ride_off(now);
    };
    auto ride_skip = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        const double more = (std::max)(story.on ? 2.0 : 0.0, std::round(ride.price * 0.8));
        if (story.on && story.money < more) return story_note(i18n::tr_lit("No te alcanza la plata para saltarlo."), 2);
        if (story.on) story.money -= more, story.dirty = true;
        const float tx = static_cast<float>(ride.to_x - tile_ox), ty = static_cast<float>(ride.to_y - tile_oy);
        auto& st = panel.imgui_state();
        st.sim_hour = std::fmod(st.sim_hour + std::hypot(tx - walk.x, ty - walk.y) * 1.3f / 8.f / 3600.f, 24.f);
        const std::string name = ride.to;
        const float z = ride.to_z;
        ride_gone();
        walk.x = tx, walk.y = ty, walk.vz = 0.f, walk.z = coop_ground(tx, ty, z + 2.5f);
        camera.target_x = tx, camera.target_y = ty, camera.target_z = walk.z + 1.6f;
        story.line_moved = story.line_at == 1;
        story_note(std::string(i18n::tr_lit("Llegaste")) + ": " + name, 1);
    };
    auto ride_tick = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = ride;
        // (test: FEDITOR_TEST_RIDE=<metres>, a car asked for on foot, to a stop about so far away, and got into when it comes)
        static const char* s_test = std::getenv("FEDITOR_TEST_RIDE");
        static double s_test_t = -1.0;
        if (s_test && coop_walk_active && !r.at) {
            if (s_test_t < 0.0) s_test_t = now;
            if (now - s_test_t > 8.0 && !people.stops.empty() && ride_call(false, false, now)) {
                const double want = std::atof(s_test);
                const auto* best = &people.stops.front();
                for (const auto& q : people.stops)
                    if (std::fabs(std::hypot(q.s.x - walk.x, q.s.y - walk.y) - want) < std::fabs(std::hypot(best->s.x - walk.x, best->s.y - walk.y) - want)) best = &q;
                ride_to(best->s.x + tile_ox, best->s.y + tile_oy, static_cast<float>(best->s.z), best->name, now);
                s_test = "";
            }
        }
        // E held, nothing beside one to get into: a taxi
        const bool e = play_shared.on && !play_shared.near_use && coop_walk_active && !play_shared.menu && !story.phone && !ImGui::GetIO().WantTextInput && glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS;
        const bool tap = e && !r.e_was;
        if (!e) r.hail = -1.0;
        else if (tap) r.hail = now;
        r.e_was = e;
        if (!r.at) {
            if (ai_ride_id) r.hail = -1.0;
            if (e && r.hail >= 0.0 && now - r.hail > 0.7 && story.job == StoryJob::None && !story.order) {
                r.hail = -1.0;
                if (ride_call(false, true, now)) r.e_was = true;
            }
            return;
        }
        play_shared.riding = r.at < 5;
        if (r.at == 1) {
            if (omsi_bus && !pending_bus_spawn && omsi_bus.get() != r.car && story_same(story_rel(omsi_bus->bus_file), r.file)) {
                r.car = omsi_bus.get(), r.at = 2, r.t = r.look_t = r.still_t = now;
            } else if (!pending_bus_spawn && now - r.t > 25.0) {
                story_note(i18n::tr_lit("Tu viaje no pudo llegar."), 2);
                r.car = nullptr, ride_gone();
            }
            return;
        }
        auto* const b = ride_car();
        if (!b || !b->oo || (b != omsi_bus.get() && r.at < 5)) return ride_gone();
        if (!coop_walk_active && r.at < 5) return ride_gone(); // (the player took another way)
        OoStatus st{};
        oo_status(b->oo, &st);
        const float kmh = std::fabs(st.speed_kmh), d = std::hypot(b->x - walk.x, b->y - walk.y);
        if (kmh > 2.f) r.still_t = now;
        switch (r.at) {
        case 2:
            if (!ai_trip.on || now - r.look_t > 8.0) { // (the player walks about: to where they are now)
                r.look_t = now;
                if (!b->waiting_stream && !ride_send(*b, walk.x, walk.y, walk.z) && now - r.t > 20.0 && d > 40.f) r.still_t = (std::min)(r.still_t, now - 30.0);
            }
            if ((d < 16.f && (kmh < 25.f || ai_trip.there)) || (ai_trip.there && d < 45.f)) {
                ride_stop();
                r.at = 3, r.t = now;
                refuse_sound(omsi::editor::SfxCue::RefuseKnock, *b, 1.3f);
                story_note(i18n::tr_lit("Llegó tu viaje: acercate y subite con E."), 1);
                log::info("ride: it is here, " + std::to_string(static_cast<int>(d)) + " m away");
            } else if (now - r.still_t > 45.0 || now - r.t > 180.0) {
                story_note(i18n::tr_lit("Tu viaje no pudo llegar."), 2);
                ride_gone();
            }
            break;
        case 3:
            if ((tap || (s_test && !*s_test && now - r.t > 3.0)) && d < 6.5f + (s_test ? 40.f : 0.f) && kmh < 3.f) ride_board(now);
            else if (d > 70.f || now - r.t > 120.0) story_note(i18n::tr_lit("El viaje se cansó de esperar y se fue."), 2), ride_off(now), r.at = 5;
            break;
        case 6:
            if (!r.to.empty()) ride_go(now);
            else if (tap && now - r.t > 1.0) ride_off(now);
            break;
        case 4: {
            const float left = std::hypot(b->x - static_cast<float>(r.to_x - tile_ox), b->y - static_cast<float>(r.to_y - tile_oy));
            if ((ai_trip.there && kmh < 3.f) || (left < 18.f && kmh < 3.f)) ride_arrive(now);
            else if (tap && kmh < 4.f && now - r.t > 2.0) ride_off(now);
            else if (now - r.still_t > 90.0) story_note(i18n::tr_lit("El tránsito no avanza: podés bajarte con E o saltar el viaje.")), r.still_t = now;
            break;
        }
        case 5:
            if (d > 75.f || now - r.t > 60.0 || b != omsi_bus.get()) ride_gone();
            break;
        default: break;
        }
    };
    // What there is to know of it, and the map to say where to
    auto ride_draw = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = ride;
        if (!coop_walk_active) return void(r.map = false);
        if ((!r.at || r.at == 5) && !r.map) return;
        const bool card = r.at && r.at != 5;
        ImGui::SetNextWindowPos(ImVec2(story_corner().x, story_corner().y + ImGui::GetFontSize() * 8.4f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(260.f, 0.f), ImVec2(360.f, 400.f));
        bool skip = false, leave = false, map = false;
        if (card && ImGui::Begin("##story_ride", nullptr, kStoryCard)) {
            char t[200];
            const auto* b = ride_car();
            const bool on_board = r.at == 4 || r.at == 6;
            if (r.at <= 2) {
                const double d = b && r.at == 2 ? std::hypot(b->x - walk.x, b->y - walk.y) : 0.0;
                if (d > 1.0) std::snprintf(t, sizeof(t), "%s: %s", i18n::tr_lit("Tu viaje viene en camino"), story_dist_text(d).c_str());
                else std::snprintf(t, sizeof(t), "%s", i18n::tr_lit("Tu viaje viene en camino"));
                ImGui::TextUnformatted(t);
            } else if (r.at == 3) ImGui::TextUnformatted(i18n::tr_lit("Llegó tu viaje: acercate y subite con E."));
            else if (r.at == 6) ImGui::TextUnformatted(i18n::tr_lit("¿A dónde vamos? Elegilo en el celular o en el mapa."));
            else {
                std::snprintf(t, sizeof(t), "%s: %s", i18n::tr_lit("Viaje a"), r.to.c_str());
                ImGui::TextUnformatted(t);
                if (b) ImGui::TextDisabled("%s", story_dist_text(std::hypot(b->x - (r.to_x - tile_ox), b->y - (r.to_y - tile_oy))).c_str());
            }
            if (!r.to.empty() && r.at >= 2) {
                const double more = (std::max)(story.on ? 2.0 : 0.0, std::round(r.price * 0.8));
                std::snprintf(t, sizeof(t), story.on ? "%s  +%s" : "%s", i18n::tr_lit("Saltar el viaje"), story_money(more).c_str());
            }
            const int a = story_ask.open ? 0
                          : r.to.empty() ? story_buttons({i18n::tr_lit("Elegir en el mapa"), on_board ? i18n::tr_lit("Bajar") : i18n::tr_lit("Cancelar")})
                          : r.at == 1    ? story_buttons({i18n::tr_lit("Cancelar")}) * 2
                          : on_board     ? story_buttons({t})* 3
                                         : story_buttons({t, i18n::tr_lit("Cancelar")});
            if (r.to.empty()) map = a == 1, leave = a == 2;
            else skip = a == 3 || (a == 1 && !on_board), leave = a == 2;
        }
        if (card) ImGui::End();
        if (map) {
            r.pick = nullptr, r.map = true, r.mx = walk.x, r.my = walk.y, r.zoom = 0.4f;
            if (!coop_walk_cursor) coop_walk_cursor = true, glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL), walk.have_mouse = false;
        }
        if (skip) return ride_skip(now);
        if (leave) return r.at == 6 ? ride_off(now) : ride_gone();
        if (!r.map) return;
        // the map, large: the streets that are loaded and the stops; a click says where to
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const ImVec2 size(vp->Size.x * 0.72f, vp->Size.y * 0.76f);
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(size);
        bool open = true;
        const std::string title = std::string(i18n::tr_lit("Elegí a dónde ir: arrastrá, rueda para acercar, clic para elegir")) + "###ride_map";
        if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollWithMouse)) {
            const ImVec2 a = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail(), c(a.x + room.x, a.y + room.y), mid((a.x + c.x) * 0.5f, (a.y + c.y) * 0.5f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImGui::InvisibleButton("##map", ImVec2((std::max)(room.x, 1.f), (std::max)(room.y, 1.f)));
            const auto& io = ImGui::GetIO();
            const bool over = ImGui::IsItemHovered();
            static float s_drag = 0.f;
            if (ImGui::IsItemActivated()) s_drag = 0.f;
            if (ImGui::IsItemActive()) r.mx -= io.MouseDelta.x / r.zoom, r.my += io.MouseDelta.y / r.zoom, s_drag += std::fabs(io.MouseDelta.x) + std::fabs(io.MouseDelta.y);
            if (over && io.MouseWheel != 0.f) {
                const float wx = r.mx + (io.MousePos.x - mid.x) / r.zoom, wy = r.my - (io.MousePos.y - mid.y) / r.zoom;
                r.zoom = (std::clamp)(r.zoom * std::pow(1.2f, io.MouseWheel), 0.08f, 4.f);
                r.mx = wx - (io.MousePos.x - mid.x) / r.zoom, r.my = wy + (io.MousePos.y - mid.y) / r.zoom;
            }
            const auto to = [&](float wx, float wy) { return ImVec2(mid.x + (wx - r.mx) * r.zoom, mid.y - (wy - r.my) * r.zoom); };
            dl->AddRectFilled(a, c, IM_COL32(17, 20, 26, 255));
            dl->PushClipRect(a, c, true);
            static std::vector<ImVec2> s_line;
            for (const auto& q : minimap.roads) {
                const ImVec2 lo = to(q.x0, q.y1), hi = to(q.x1, q.y0);
                if (hi.x < a.x || lo.x > c.x || hi.y < a.y || lo.y > c.y) continue;
                s_line.clear();
                for (const ImVec2& p : q.pts) s_line.push_back(to(p.x, p.y));
                dl->AddPolyline(s_line.data(), static_cast<int>(s_line.size()), IM_COL32(104, 114, 132, 255), ImDrawFlags_None, (std::max)(q.width * r.zoom, 1.5f));
            }
            const std::string* near_name = nullptr;
            float near_d = 14.f;
            ImVec2 near_at{};
            double gx = 0.0, gy = 0.0;
            float gz = 0.f;
            for (const auto& q : people.stops) {
                const ImVec2 p = to(static_cast<float>(q.s.x), static_cast<float>(q.s.y));
                if (p.x < a.x || p.x > c.x || p.y < a.y || p.y > c.y) continue;
                dl->AddCircleFilled(p, 5.f, IM_COL32(255, 255, 255, 255)), dl->AddCircleFilled(p, 3.5f, IM_COL32(28, 108, 214, 255));
                if (const float d = std::hypot(p.x - io.MousePos.x, p.y - io.MousePos.y); over && d < near_d && !q.name.empty()) near_d = d, near_name = &q.name, near_at = p, gx = q.s.x, gy = q.s.y, gz = static_cast<float>(q.s.z);
            }
            const ImVec2 me = to(walk.x, walk.y);
            dl->AddCircleFilled(me, 7.f, IM_COL32(255, 255, 255, 255)), dl->AddCircleFilled(me, 5.f, IM_COL32(222, 52, 46, 255));
            if (near_name) {
                const std::string s = omsi::text::on_screen(*near_name);
                const ImVec2 ts = ImGui::CalcTextSize(s.c_str());
                dl->AddRectFilled(ImVec2(near_at.x + 10.f, near_at.y - ts.y - 6.f), ImVec2(near_at.x + ts.x + 22.f, near_at.y + 2.f), IM_COL32(30, 34, 44, 240), 5.f);
                dl->AddText(ImVec2(near_at.x + 16.f, near_at.y - ts.y - 2.f), IM_COL32(255, 255, 255, 255), s.c_str());
            }
            dl->PopClipRect();
            if (ImGui::IsItemDeactivated() && s_drag < 5.f && over) {
                if (!near_name) gx = r.mx + (io.MousePos.x - mid.x) / r.zoom, gy = r.my - (io.MousePos.y - mid.y) / r.zoom, gz = coop_ground(static_cast<float>(gx), static_cast<float>(gy), walk.z + 60.f);
                const auto to_what = r.pick;
                r.map = false;
                if (to_what) to_what(gx + tile_ox, gy + tile_oy, gz, near_name ? *near_name : std::string(i18n::tr_lit("El punto del mapa")));
                else ride_to(gx + tile_ox, gy + tile_oy, gz, near_name ? *near_name : std::string(i18n::tr_lit("El punto del mapa")), now);
            }
        }
        ImGui::End();
        if (!open) r.map = false;
    };
