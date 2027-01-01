    // (included by mod_story.inc.cpp, after mod_refuse and before mod_phone.) Work with the breakdown truck: it is lent, and
    // calls come in: somebody has broken down at a kerb some streets away. The truck stops just ahead of the car with its
    // hook towards it, the cable draws the car up and lifts its nose, and it is towed to the workshop. The car is one of the
    // traffic's (oo_traffic_tow_*); what is asked of it goes through `ai_tow`, between two of its steps (mod_ai_traffic).
    //   The truck's own frame: x right, y ahead, z up; its hook hangs behind it.
    struct TowJob {
        int at = 0;   // 0 nothing, 1 the truck is coming, 2 at work, 3 done: the truck is to be left
        int step = 0; // 0 waits for a call, 1 is asked, 2 on the way there, 3 on the way to the workshop, 4 there: it comes off the hook
        bool here = false;
        const void* truck = nullptr;
        double t = 0.0, step_t = 0.0, ask_t = 0.0, lamp_t = 0.0;
        double cx = 0.0, cy = 0.0, sx = 0.0, sy = 0.0; // the call and the workshop, in the world
        float cz = 0.f, sz = 0.f;
        bool shop = false, was_hung = false;
        float km = 0.f;
        double pay = 0.0, earned = 0.0;
        int cars = 0, crashes = 0;
        bool f_was = false;
    } tow;
    constexpr float kTowHookY = -2.93f;
    const std::string tow_file = "Vehicles\\Feditor_Coches\\grua_a.ovh";
    auto tow_truck = [&]() -> OmsiBusInst* {
        if (!tow.here) return nullptr;
        if (omsi_bus && omsi_bus.get() == tow.truck) return omsi_bus.get();
        for (auto& q : parked_buses)
            if (q.get() == tow.truck) return q.get();
        return nullptr;
    };
    // (for the traffic: where the hook is at this moment)
    ai_tow.hook_at = [&](double out[3]) {
        auto* const b = tow.at == 2 ? tow_truck() : nullptr;
        if (!b || !b->oo) return false;
        const auto m = refuse_frame_of(*b);
        const auto h = refuse_out(m, 0.f, kTowHookY, 0.f);
        out[0] = h.x, out[1] = h.y, out[2] = std::atan2(m._21, m._22) * 57.29578;
        return true;
    };
    auto tow_free = [&](bool delivered) { // (no car on the hook or waiting any more)
        ai_tow.want = ai_tow.start = false;
        if (ai_tow.id) ai_tow.end = delivered ? 1 : 0;
    };
    auto tow_next = [&](double now, double lo, double hi) {
        tow.step = 0, tow.step_t = now + story_random(lo, hi), tow.was_hung = false;
        story_shared.goal = false;
    };
    // Why it cannot be begun now, or nothing
    auto tow_why = [&](bool driving) -> const char* {
        namespace i18n = omsi::ui::i18n;
        std::error_code ec;
        if (!own_cars.there.load() || !std::filesystem::exists(cfg.omsi_root / std::filesystem::u8path(tow_file), ec)) return i18n::tr_lit("Hace falta el pack de vehículos de Feditor, con los de servicio.");
        if (refuse.at || tow.at || story.line_at || (story.job != StoryJob::None && story.job != StoryJob::Offer) || omsi::duty::current().active) return i18n::tr_lit("Primero terminá el trabajo que tenés.");
        if (!ai_traffic || !panel.imgui_state().ai_traffic_on) return i18n::tr_lit("Prendé el tráfico de IA: los que se quedan en la calle son de ahí.");
        if (driving || !coop_walk_active) return i18n::tr_lit("Bajate con F7: el camión se toma a pie.");
        return nullptr;
    };
    auto tow_begin = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        float p[4];
        if (pending_bus_spawn || !story_place(walk.x, walk.y, 9.f, 120.f, true, p)) return story_note(i18n::tr_lit("No hay una calle cerca donde dejar el camión."), 2);
        tow = {};
        tow.at = 1, tow.t = now, tow.crashes = story.crashes;
        bus_spawn_at = std::array<float, 3>{p[0], p[1], p[3]};
        bus_spawn_keep_next = omsi_bus != nullptr;
        tow.truck = omsi_bus.get(); // (until it is there: the one before it)
        request_spawn_omsi_bus(story_u8(cfg.omsi_root / std::filesystem::u8path(tow_file)));
        story.next_offer = now + 1e6;
        story_goal(p[0] + tile_ox, p[1] + tile_oy, p[2], i18n::tr_lit("Grúa"));
        story_note(i18n::tr_lit("La grúa está llegando. Subite con F7."));
    };
    auto tow_end = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        if (!tow.at) return;
        if (tow.at == 2 && tow.step >= 2 && story.on) { // (somebody was left in the street)
            ++story.jobs, story.stars += 1.0;
            story_rate(5, 1.0, 0);
            story_note(i18n::tr_lit("Dejaste a alguien esperando la grúa: baja tu puntaje."), 2);
        }
        tow_free(false);
        story_shared.goal = false;
        story.next_offer = now + story_random(15.0, 35.0);
        tow.step = 0, tow.at = tow.here ? 3 : 0;
        if (tow.at) story_note(i18n::tr_lit("Listo: estacioná, bajate con F7 y dejá la grúa ahí."));
    };
    auto tow_truck_gone = [&]() {
        if (auto* b = tow_truck()) {
            if (b == omsi_bus.get()) despawn_omsi_bus();
            else
                for (std::size_t i = 0; i < parked_buses.size(); ++i)
                    if (parked_buses[i].get() == b) {
                        bus_release(*parked_buses[i]);
                        parked_buses.erase(parked_buses.begin() + static_cast<std::ptrdiff_t>(i));
                        break;
                    }
        }
        tow.truck = nullptr, tow.here = false, tow.at = 0;
    };
    // The next call: where, and what it pays. False: no place found just now
    auto tow_call = [&](float x, float y) {
        float p[4];
        if (!tow.shop) {
            if (!story_place(x, y, 150.f, 900.f, false, p)) return false;
            tow.shop = true, tow.sx = p[0] + tile_ox, tow.sy = p[1] + tile_oy, tow.sz = p[2];
        }
        const int tier = story_tier(5);
        if (!story_place(x, y, 260.f, static_cast<float>(900.0 * kStoryFar[tier]), false, p)) return false;
        tow.cx = p[0] + tile_ox, tow.cy = p[1] + tile_oy, tow.cz = p[2];
        // (as the crow flies, and a third more for the streets)
        tow.km = 0.0013f * static_cast<float>(std::hypot(p[0] - x, p[1] - y) + std::hypot(tow.cx - tow.sx, tow.cy - tow.sy));
        tow.pay = std::round((24.0 + 11.0 * tow.km) * kStoryPay[tier] * (story_night() ? 1.25 : 1.0) * (story_wet() ? 1.15 : 1.0));
        return true;
    };
    auto tow_hook_now = [&]() { // (asked for: the traffic does it with its next step)
        if (ai_tow.state == 2) ai_tow.start = true;
    };
    auto tow_tick = [&](double now, float dt) {
        namespace i18n = omsi::ui::i18n;
        auto& r = tow;
        ai_tow.busy = r.at != 0, ai_tow.truck = r.at == 2 ? r.truck : nullptr;
        if (!r.at) return;
        const bool driving = bus_drive_active && omsi_bus && omsi_bus->oo;
        const float x = driving ? omsi_bus->x : walk.x, y = driving ? omsi_bus->y : walk.y;
        if (r.at == 1) {
            const bool there = omsi_bus && !pending_bus_spawn && omsi_bus.get() != r.truck && story_same(story_rel(omsi_bus->bus_file), tow_file);
            if (there) {
                r.here = true, r.truck = omsi_bus.get(), r.at = 2, r.t = now;
                tow_next(now, 5.0, 9.0);
                log::info("tow: the truck is here");
            } else if (!pending_bus_spawn && now - r.t > 25.0) {
                story_note(i18n::tr_lit("La grúa no pudo llegar."), 2);
                r.at = 0, story_shared.goal = false, story.next_offer = now + 15.0;
            }
            return;
        }
        OmsiBusInst* const b = tow_truck();
        if (!b || !b->oo) { // (taken off the map)
            tow_free(false);
            r = {}, story_shared.goal = false, story.next_offer = now + 15.0;
            return;
        }
        if (r.at == 3) {
            if ((driving && b != omsi_bus.get()) || (!driving && std::hypot(b->x - x, b->y - y) > 28.f)) tow_truck_gone();
            return;
        }
        if (dt <= 0.f) return;
        if (!ai_traffic || !panel.imgui_state().ai_traffic_on) {
            story_note(i18n::tr_lit("Sin tráfico de IA no hay llamados: se terminó el turno."), 2);
            r.step = 0; // (nobody's fault)
            return tow_end(now);
        }
        OoStatus st{};
        oo_status(b->oo, &st);
        const float kmh = std::fabs(st.speed_kmh);
        // its amber lights: about the broken car, and with one on the hook
        const float cx = static_cast<float>(r.cx - tile_ox), cy = static_cast<float>(r.cy - tile_oy);
        const bool works = r.step >= 3 || (r.step == 2 && ai_tow.id && std::hypot(b->x - cx, b->y - cy) < 45.f);
        const bool blink = std::fmod(now, 0.9) < 0.45;
        oo_set_var(b->oo, "serv_baliza_A", works && blink ? 1.f : 0.f);
        oo_set_var(b->oo, "serv_baliza_B", works && !blink ? 1.f : 0.f);
        switch (r.step) {
        case 0:
            if (now < r.step_t || ai_tow.id || ai_tow.end >= 0) break;
            if (tow_call(b->x, b->y)) r.step = 1, r.ask_t = now, log::info("tow: a call");
            else r.step_t = now + 6.0;
            break;
        case 1:
            if (now - r.ask_t > 40.0) tow_next(now, 15.0, 30.0);
            break;
        case 2: {
            const float reach = std::hypot(b->x - cx, b->y - cy);
            if (!ai_tow.id) {
                // (the streets are there as one comes near; the car stands before one sees it)
                if (reach < 270.f && !ai_tow.want) ai_tow.want = true, ai_tow.x = cx, ai_tow.y = cy, ai_tow.radius = 110.0, ai_tow.near_ = 0.0;
                if (r.was_hung || reach < 90.f) { // (gone, or no kerb free there)
                    ai_tow.want = false;
                    story_note(i18n::tr_lit("Ya se arregló solo: te pagan el viaje."), 1);
                    if (story.on) story_earn(8.0, 0.0, i18n::tr_lit("Grúa"));
                    tow_next(now, 6.0, 15.0);
                }
                break;
            }
            if (!r.was_hung && ai_tow.state) { // (it stands here)
                r.was_hung = true, r.cx = ai_tow.v[0] + tile_ox, r.cy = ai_tow.v[1] + tile_oy, r.cz = static_cast<float>(ai_tow.v[2]);
                story_goal(r.cx, r.cy, r.cz, i18n::tr_lit("Auto averiado"));
            }
            const bool foot = coop_walk_active && !driving && !coop_walk_edit && !coop_walk_cursor && !play_shared.menu && !ImGui::GetIO().WantTextInput;
            const bool f = foot && glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS;
            if (f && !r.f_was && kmh < 1.5f && std::hypot(ai_tow.v[0] - x, ai_tow.v[1] - y) < 9.0) tow_hook_now();
            r.f_was = f;
            if (ai_tow.state >= 3) {
                r.step = 3, r.step_t = now;
                refuse_sound(omsi::editor::SfxCue::BagSoft, *b, 0.7f);
                story_goal(r.sx, r.sy, r.sz, i18n::tr_lit("Taller"));
                story_note(i18n::tr_lit("El cable lo está trayendo: esperá a que quede levantado."));
            }
            break;
        }
        case 3:
            if (!ai_tow.id || !ai_tow.state) { // (lost on the way)
                story_note(i18n::tr_lit("Se perdió el auto que llevabas."), 2);
                tow_free(false);
                tow_next(now, 8.0, 16.0);
                break;
            }
            if (ai_tow.state < 3) { // (driven off before it was on the hook: it still waits there)
                r.step = 2, r.was_hung = false;
                story_note(i18n::tr_lit("Se soltó el cable: arrimate de nuevo y esperá a que lo levante."), 2);
                break;
            }
            if (ai_tow.state == 4 && kmh < 1.5f && std::hypot(b->x + tile_ox - r.sx, b->y + tile_oy - r.sy) < 22.0) r.step = 4, r.step_t = now, story_shared.goal = false;
            break;
        case 4:
            if (kmh > 3.f) { // (not yet)
                r.step = 3;
                story_goal(r.sx, r.sy, r.sz, i18n::tr_lit("Taller"));
                break;
            }
            if (now - r.step_t < 2.5) break;
            tow_free(true);
            ++r.cars;
            if (story.on) {
                const double stars = (std::clamp)(5.0 - 0.8 * (std::max)(0, story.crashes - r.crashes), 1.0, 5.0), pay = std::round(r.pay * (0.6 + 0.08 * stars));
                const int xp = 22 + static_cast<int>(8.f * r.km), lv = story_level();
                ++story.jobs, story.stars += stars, story.xp += xp;
                story_rate(5, stars, xp);
                char t[64];
                std::snprintf(t, sizeof(t), "  %.1f/5", stars);
                story_earn(pay, 0.0, std::string(i18n::tr_lit("Grúa")) + t);
                story_meta_add(stars, pay);
                r.earned += pay;
                if (story_level() > lv) story_note(std::string(i18n::tr_lit("Subiste de nivel")) + ": " + std::to_string(story_level()), 1);
            } else {
                story_note(i18n::tr_lit("Entregado en el taller."), 1);
            }
            r.crashes = story.crashes;
            tow_next(now, 8.0, 18.0);
            break;
        }
    };
    auto tow_draw = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = tow;
        if (r.at != 1 && r.at != 2) return;
        auto* const b = tow_truck();
        const float fs = ImGui::GetFontSize();
        ImGui::SetNextWindowPos(ImVec2(story_corner().x, story_corner().y + fs * 8.4f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(270.f, 0.f), ImVec2(340.f, 500.f));
        if (ImGui::Begin("##tow", nullptr, kStoryCard)) {
            ImGui::PushTextWrapPos(320.f);
            if (r.at == 1 || !b) {
                ImGui::TextUnformatted(i18n::tr_lit("La grúa está llegando. Subite con F7."));
            } else {
                ImGui::Text("%s: %d", i18n::tr_lit("Autos remolcados"), r.cars);
                if (story.on && r.earned > 0.0) ImGui::Text("%s", story_money(r.earned).c_str());
                char t[200]{};
                int a = 0;
                bool ends = true;
                switch (r.step) {
                case 0: ImGui::TextUnformatted(i18n::tr_lit("Esperando un llamado…")); break;
                case 1: {
                    ImGui::TextUnformatted(i18n::tr_lit("Un auto quedó en la calle y no puede seguir."));
                    std::snprintf(t, sizeof(t), i18n::tr_lit("A %.0f m, y de ahí al taller"), static_cast<double>(std::hypot(r.cx - tile_ox - b->x, r.cy - tile_oy - b->y)));
                    ImGui::TextUnformatted(t);
                    if (story.on) ImGui::Text("%s", story_money(r.pay).c_str());
                    if (!story_ask.open) a = story_buttons({i18n::tr_lit("Ir a buscarlo"), i18n::tr_lit("No puedo")});
                    if (a == 1) r.step = 2, r.step_t = now, r.was_hung = false, r.crashes = story.crashes, story_goal(r.cx, r.cy, r.cz, i18n::tr_lit("Auto averiado"));
                    else if (a == 2) tow_next(now, 15.0, 30.0);
                    ends = false;
                    break;
                }
                case 2: {
                    if (!ai_tow.id || !ai_tow.state) {
                        ImGui::TextUnformatted(i18n::tr_lit("Andá hasta el auto averiado."));
                        break;
                    }
                    // where its nose is, seen from the hook
                    const auto m = refuse_frame_of(*b);
                    const double h = ai_tow.v[3] * 0.01745329252;
                    const auto q = refuse_in(m, static_cast<float>(ai_tow.v[0] + std::sin(h) * ai_tow.v[4]), static_cast<float>(ai_tow.v[1] + std::cos(h) * ai_tow.v[4]), static_cast<float>(ai_tow.v[2]));
                    const float back = kTowHookY - q.y, reach = std::hypot(q.x, back);
                    if (ai_tow.state == 2) {
                        ImGui::TextUnformatted(i18n::tr_lit("Está a mano. Quedate quieto y enganchalo."));
                        ImGui::BeginDisabled(ai_tow.start);
                        if (!story_ask.open && story_buttons({i18n::tr_lit("Enganchar")}) == 1) {
                            OoStatus st{};
                            oo_status(b->oo, &st);
                            if (std::fabs(st.speed_kmh) < 1.5f) tow_hook_now();
                        }
                        ImGui::EndDisabled();
                        ends = false;
                    } else if (reach > 30.f) {
                        std::snprintf(t, sizeof(t), "%s  %.0f m", i18n::tr_lit("Andá hasta el auto averiado."), static_cast<double>(reach));
                        ImGui::TextUnformatted(t);
                    } else if (back < -0.6f) {
                        ImGui::TextUnformatted(i18n::tr_lit("Pasalo y pará adelante de él, con la cola de la grúa hacia su trompa."));
                    } else if (std::fabs(q.x) > 4.f) {
                        std::snprintf(t, sizeof(t), i18n::tr_lit("Estás corrido %.1f m: alineate con el auto."), static_cast<double>(std::fabs(q.x)));
                        ImGui::TextUnformatted(t);
                    } else if (reach > 21.f) {
                        std::snprintf(t, sizeof(t), i18n::tr_lit("Retrocedé %.1f m."), static_cast<double>(reach - 20.f));
                        ImGui::TextUnformatted(t);
                    } else {
                        ImGui::TextUnformatted(i18n::tr_lit("Alineate con el auto: hay algo en el medio o están cruzados."));
                    }
                    break;
                }
                case 3:
                    if (ai_tow.state == 3) {
                        ImGui::TextUnformatted(ai_tow.v[5] > 0.03 ? i18n::tr_lit("Tirando del cable…") : i18n::tr_lit("Levantándolo…"));
                        ImGui::ProgressBar(ai_tow.v[5] > 0.03 ? (std::clamp)(1.f - static_cast<float>(ai_tow.v[5]) / 20.f, 0.f, 1.f) : static_cast<float>(ai_tow.v[6]), ImVec2(-1.f, 5.f), "");
                    } else {
                        std::snprintf(t, sizeof(t), "%s  %.0f m", i18n::tr_lit("Llevalo al taller, despacio."), std::hypot(b->x + tile_ox - r.sx, b->y + tile_oy - r.sy));
                        ImGui::TextUnformatted(t);
                    }
                    break;
                default: ImGui::TextUnformatted(i18n::tr_lit("Bajándolo en el taller…")); ends = false; break;
                }
                if (ends && !story_ask.open && story_buttons({i18n::tr_lit("Terminar el turno")}) == 1) tow_end(now);
            }
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
    };
