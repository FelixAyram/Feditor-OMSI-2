// clang-format off
    // The mouse in the cab while it does not steer (O): what it is over says what it is, and a click works it.
    // (included by mod_omsi_bus.inc.cpp.) The switches are the [mouseevent]s of the bus, then those of the .sco within
    // kCabReach, as in openOMSI; the words are openOMSI's too (oo_control_name), the trigger's own name below them.
    struct CabMouse {
        std::string event;          // under the cursor, empty: nothing that can be pressed
        std::int32_t object = 0;    // the map object it belongs to, 0: the bus
        std::string name, name_of;  // its name in words, and the trigger and language that is of
        float x = -1.f, y = -1.f;   // where the cursor was when it was looked for
        double next = 0.0;          // and when it is looked for again with the cursor still
        bool was_down = false;
        std::string held;           // the one held down
        std::int32_t held_object = 0;
    } cab;
    constexpr float kCabReach = 50.f;

    auto cab_look = [&](OmsiBusInst& b, float mx, float my, float fw, float fh) {
        cab.event.clear();
        cab.object = 0;
        float wvp[16]{};
        camera.build_world_view_proj(fh > 0.f ? fw / fh : 1.6f, wvp);
        const auto w = static_cast<std::uint32_t>(fw), h = static_cast<std::uint32_t>(fh);
        static std::vector<std::size_t> s_chunks;
        s_chunks.clear();
        for (const auto ch : b.chunks)
            if (ch != kNoChunk) s_chunks.push_back(ch);
        for (const auto ch : b.sec_chunks)
            if (ch != kNoChunk) s_chunks.push_back(ch);
        if (!s_chunks.empty())
            if (const auto hit = renderer.pick_chunk(mx, my, w, h, wvp, true, s_chunks.data(), s_chunks.size()))
                if (const auto me = renderer.chunk_mouseevent(*hit); me && !me->empty()) {
                    cab.event = *me;
                    return;
                }
        static std::vector<std::pair<std::size_t, std::size_t>> s_places; // chunk, sco_dynamic_scene_refs index
        s_chunks.clear();
        s_places.clear();
        for (std::size_t i = 0; i < sco_dynamic_scene_refs.size(); ++i) {
            const auto& r = sco_dynamic_scene_refs[i];
            if (!(r.flags & kScoDynPress) || r.scene_index >= scene_places.size()) continue;
            const auto& sp = scene_places[r.scene_index];
            const float dx = sp.tx - b.x, dy = sp.ty - b.y;
            if (!sp.alive || dx * dx + dy * dy > kCabReach * kCabReach) continue;
            s_chunks.push_back(sp.chunk);
            s_places.emplace_back(sp.chunk, i);
        }
        if (s_chunks.empty()) return;
        const auto hit = renderer.pick_chunk(mx, my, w, h, wvp, false, s_chunks.data(), s_chunks.size());
        if (!hit) return;
        for (const auto& [chunk, i] : s_places) {
            if (chunk != *hit) continue;
            const auto& r = sco_dynamic_scene_refs[i];
            const auto& sp = scene_places[r.scene_index];
            if (!r.sco || sp.sco_mesh_index < 0 || static_cast<std::size_t>(sp.sco_mesh_index) >= r.sco->meshes.size()) return;
            cab.event = r.sco->meshes[static_cast<std::size_t>(sp.sco_mesh_index)].mouse_event;
            cab.object = sp.object_id;
            return;
        }
    };

    // A click fires the trigger and letting go its `_off`, as Omsi.exe does - for the bus the same path as a key (oo_key).
    auto cab_mouse = [&](OmsiBusInst& b) {
        const bool lmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        const bool click = lmb && !cab.was_down;
        const bool free = b.oo && !ImGui::GetIO().WantCaptureMouse && glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL;
        const bool looks = free && !mouse_drive.on && panel.imgui_state().gfx.bus_labels;
        if (!looks && !lmb) cab.event.clear();
        if ((looks && !lmb) || (free && click)) {
            float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            // (the bus moves under a cursor at rest: ten times a second; a moving one, every third pixel)
            const double now = glfwGetTime();
            if (click || now >= cab.next || std::fabs(mx - cab.x) + std::fabs(my - cab.y) >= 3.f) {
                cab.x = mx;
                cab.y = my;
                cab.next = now + 0.1;
                cab_look(b, mx, my, fw, fh);
            }
        }
        if (free && click && !cab.event.empty()) {
            cab.held = cab.event;
            cab.held_object = cab.object;
            log::info("omsi bus mouseevent " + cab.held + (cab.held_object ? " of object " + std::to_string(cab.held_object) : ""));
            if (cab.held_object) scenery_scripts.mouse_event(cab.held_object, cab.held, true);
            else oo_key(b.oo, cab.held.c_str(), 1);
        } else if (!lmb && !cab.held.empty()) {
            if (cab.held_object) scenery_scripts.mouse_event(cab.held_object, cab.held, false);
            else if (b.oo) oo_key(b.oo, cab.held.c_str(), 0);
            cab.held.clear();
        }
        cab.was_down = lmb;
    };

    auto cab_label_draw = [&]() {
        if (cab.event.empty() || !bus_drive_active || !omsi_bus || mouse_drive.on || !panel.imgui_state().gfx.bus_labels ||
            ImGui::GetIO().WantCaptureMouse)
            return;
        static const char* const kCode[ui::i18n::kLangCount] = {"es", "en", "de", "fr", "pt", "ru", "zh", "it", "pl",
                                                                "uk", "cs", "tr", "hu", "ko", "ja", "nl", "ro", "lb"};
        const char* code = kCode[static_cast<int>(ui::i18n::language())];
        if (const std::string of = code + (":" + cab.event); of != cab.name_of) {
            char buf[256]{};
            cab.name = oo_control_name(cab.event.c_str(), code, buf, sizeof(buf)) > 0 ? buf : cab.event;
            cab.name_of = of;
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const bool two = cab.name != cab.event;
        const ImVec2 a = ImGui::CalcTextSize(cab.name.c_str()), v = two ? ImGui::CalcTextSize(cab.event.c_str()) : ImVec2(0.f, 0.f);
        const ImVec2 size((std::max)(a.x, v.x) + 16.f, a.y + v.y + 10.f);
        const ImVec2 m = ImGui::GetIO().MousePos;
        const float x = (std::max)(vp->Pos.x, (std::min)(m.x + 18.f, vp->Pos.x + vp->Size.x - size.x - 4.f));
        const float y = m.y + 22.f + size.y > vp->Pos.y + vp->Size.y ? m.y - size.y - 8.f : m.y + 22.f;
        fg->AddRectFilled(ImVec2(x, y), ImVec2(x + size.x, y + size.y), IM_COL32(0, 0, 0, 185), 5.f);
        fg->AddText(ImVec2(x + 8.f, y + 5.f), IM_COL32(255, 255, 255, 240), cab.name.c_str());
        if (two) fg->AddText(ImVec2(x + 8.f, y + 5.f + a.y), IM_COL32(170, 180, 190, 230), cab.event.c_str());
    };
