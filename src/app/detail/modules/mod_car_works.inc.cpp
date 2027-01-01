    // ===== The player's car: gears, aids and what the works say on the screen (ffi car_driver.rs) ================
    // A car or a van driven by the player has an engine, a box and tyres of its own (openOMSI rigid/car.rs); buses do not
    // come here. The settings are the same for every car and are kept in feditor_autos.txt.
    struct CarPrefs {
        OoCarSetup s{0, 0, 1.f, 1, 1};
        bool panel = true, read = false;
    } car_prefs;
    const auto car_prefs_file = []() { return options::editor_ui_prefs_path().parent_path() / "feditor_autos.txt"; };
    const auto car_prefs_read = [&]() {
        if (std::exchange(car_prefs.read, true)) return;
        std::ifstream f(car_prefs_file());
        for (std::string l; std::getline(f, l);) {
            const auto eq = l.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = l.substr(0, eq);
            const int v = std::atoi(l.c_str() + eq + 1);
            auto& s = car_prefs.s;
            if (k == "caja") s.shifting = std::clamp(v, 0, 2);
            else if (k == "marchas") s.gears = v < 3 ? 0 : (std::min)(v, 9);
            else if (k == "desarrollo") s.long_drive = std::clamp(v, 75, 130) * 0.01f;
            else if (k == "ayudas") s.aids = v != 0;
            else if (k == "giro_facil") s.easy_steer = v != 0;
            else if (k == "tablero") car_prefs.panel = v != 0;
        }
    };
    const auto car_prefs_save = [&]() {
        const auto& s = car_prefs.s;
        std::ofstream(car_prefs_file(), std::ios::trunc) << "caja=" << s.shifting << "\nmarchas=" << s.gears << "\ndesarrollo=" << std::lround(s.long_drive * 100.f)
                                                         << "\nayudas=" << s.aids << "\ngiro_facil=" << s.easy_steer << "\ntablero=" << (car_prefs.panel ? 1 : 0) << "\n";
        oo_car_setup(&s);
    };
    // once the bus or car is on the map (the DLL is there)
    const auto car_works_start = [&](OmsiBusInst& b) {
        car_prefs_read();
        oo_car_setup(&car_prefs.s);
        b.car_works = oo_car_state(b.oo, nullptr) > 0;
    };
    // The page in Ajustes > Controles
    const auto car_works_options = [&]() {
        using omsi::ui::i18n::tr_lit;
        car_prefs_read();
        auto& s = car_prefs.s;
        bool save = false;
        const auto tip = [](const char* t) {
            if (!t || !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) return;
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(380.f);
            ImGui::TextUnformatted(t);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        };
        const auto left = [&](const char* t, const char* help) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(t);
            tip(help);
            ImGui::SameLine(230.f);
            ImGui::SetNextItemWidth(250.f);
        };
        ImGui::PushID("autos");
        ImGui::Spacing();
        ImGui::SeparatorText(tr_lit("Autos"));
        const char* const box[3] = {tr_lit("Automática"), tr_lit("Manual, sin embrague"), tr_lit("Manual, con embrague")};
        left(tr_lit("Caja de cambios"), tr_lit("Vale para los autos y furgonetas que manejás. Los buses usan su propia caja."));
        save |= ImGui::Combo("##caja", &s.shifting, box, 3);
        tip(tr_lit("Subir y bajar marcha: los botones de cambio del volante o del mando. Con palanca en H, cada posición es su marcha. Con embrague, el motor se puede apagar."));
        left(tr_lit("Cantidad de marchas"), tr_lit("0: las que trae cada auto."));
        int gears = s.gears;
        if (ImGui::SliderInt("##marchas", &gears, 0, 9, gears < 3 ? tr_lit("La del auto") : "%d", ImGuiSliderFlags_AlwaysClamp)) s.gears = gears < 3 ? 0 : gears;
        save |= ImGui::IsItemDeactivatedAfterEdit();
        left(tr_lit("Largo de las marchas"), tr_lit("Más corto acelera mejor. Más largo gira más bajo y llega a más velocidad si el motor da."));
        float pct = s.long_drive * 100.f;
        if (ImGui::SliderFloat("##largo", &pct, 75.f, 130.f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp)) s.long_drive = pct * 0.01f;
        save |= ImGui::IsItemDeactivatedAfterEdit();
        const auto tick = [&](const char* t, int32_t& v, const char* help) {
            bool on = v != 0;
            ImGui::PushID(t);
            left(t, help);
            if (ImGui::Checkbox("##v", &on)) v = on ? 1 : 0, save = true;
            ImGui::PopID();
        };
        tick(tr_lit("Ayudas del auto (ABS, ESP)"), s.aids, tr_lit("Cada auto usa las que trae: los viejos no tienen ninguna. Apagado, ninguno las usa."));
        tick(tr_lit("Dirección fácil con teclado"), s.easy_steer, tr_lit("Con teclas, mouse o mando no deja girar más de lo que agarran las gomas. Con volante no hace nada."));
        int32_t panel_on = car_prefs.panel;
        tick(tr_lit("Marcha y revoluciones en pantalla"), panel_on, nullptr);
        car_prefs.panel = panel_on != 0;
        ImGui::BeginDisabled(!omsi_bus || !omsi_bus->oo || !omsi_bus->car_works);
        if (ImGui::Button(tr_lit("Cambiar gomas"))) oo_car_new_tyres(omsi_bus->oo);
        ImGui::EndDisabled();
        tip(tr_lit("Pone cuatro gomas nuevas en el auto que manejás. Se gastan al patinar y se les hace un plano al frenar con las ruedas trabadas."));
        if (save) car_prefs_save();
        ImGui::PopID();
    };
    // Over the picture while a car is driven: the gear, the revolutions and the lamps of what is at work
    const auto car_works_draw = [&]() {
        if (!car_prefs.panel || !bus_drive_active || !omsi_bus || !omsi_bus->oo || !omsi_bus->car_works) return;
        OoCarWorks c{};
        if (oo_car_state(omsi_bus->oo, &c) <= 0) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImFont* font = ImGui::GetFont();
        const float u = ImGui::GetFontSize(), w = u * 15.6f, h = u * 2.7f;
        const ImVec2 p(vp->Pos.x + (vp->Size.x - w) * 0.5f, vp->Pos.y + vp->Size.y - h - u * 1.2f);
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(17, 20, 26, 215), u * 0.45f);
        char g[8];
        if (c.gear < 0) std::snprintf(g, sizeof(g), "R");
        else if (c.gear == 0) std::snprintf(g, sizeof(g), "N");
        else std::snprintf(g, sizeof(g), c.shifting == 0 ? "D%d" : "%d", c.gear);
        const ImVec2 gs = font->CalcTextSizeA(u * 1.7f, FLT_MAX, 0.f, g);
        dl->AddText(font, u * 1.7f, ImVec2(p.x + u * 1.6f - gs.x * 0.5f, p.y + (h - gs.y) * 0.5f), IM_COL32(255, 255, 255, 245), g);
        // the revolutions: a bar, red near the cut-out
        const float x0 = p.x + u * 3.2f, x1 = p.x + w - u * 3.3f, y = p.y + u * 0.65f, bh = u * 0.5f;
        const float full = (std::max)(c.rpm_limit, 1.f), f = std::clamp(c.rpm / full, 0.f, 1.f);
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + bh), IM_COL32(255, 255, 255, 40), bh * 0.4f);
        if (f > 0.01f) dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * f, y + bh), f > 0.9f ? IM_COL32(235, 70, 58, 255) : IM_COL32(120, 200, 255, 255), bh * 0.4f);
        const ImU32 off = IM_COL32(255, 255, 255, 70), lit = IM_COL32(255, 190, 60, 255), red = IM_COL32(255, 90, 78, 255);
        float x = x0;
        const auto word = [&](const char* t, ImU32 col) {
            dl->AddText(font, u * 0.72f, ImVec2(x, p.y + u * 1.5f), col, t);
            x += font->CalcTextSizeA(u * 0.72f, FLT_MAX, 0.f, t).x + u * 0.55f;
        };
        static const char* const kLamp[3] = {"ABS", "TC", "ESP"};
        for (int i = 0; i < 3; ++i)
            if (c.has & (1 << i)) word(kLamp[i], (c.at_work & (1 << i)) ? lit : off);
        if (c.brakes < 0.9f) word(omsi::ui::i18n::tr_lit("Frenos calientes"), red);
        if (*std::max_element(c.wear, c.wear + 4) > 0.8f) word(omsi::ui::i18n::tr_lit("Gomas gastadas"), red);
        else if (*std::max_element(c.flat_mm, c.flat_mm + 4) > 0.4f) word(omsi::ui::i18n::tr_lit("Goma con plano"), red);
        if (c.health < 0.9f) word(omsi::ui::i18n::tr_lit("Motor dañado"), red);
        if (c.bent_deg > 0.4f) word(omsi::ui::i18n::tr_lit("Rueda torcida"), red);
        // the four tyres from above: blue cold, green right, red too hot; as full as there is tread left
        for (int i = 0; i < 4; ++i) {
            const float t = (c.tyre_c[i] - c.best_c) / 45.f, tw = u * 0.62f, th = u * 0.98f;
            const ImVec2 q(x1 + u * (i % 2 ? 1.75f : 0.75f), p.y + u * (i < 2 ? 0.27f : 1.45f));
            const auto mix = [&](int cold, int right, int hot) { return static_cast<int>(t < 0.f ? right + (cold - right) * (std::min)(-t, 1.f) : right + (hot - right) * (std::min)(t, 1.f)); };
            dl->AddRectFilled(q, ImVec2(q.x + tw, q.y + th), IM_COL32(255, 255, 255, 40), u * 0.15f);
            dl->AddRectFilled(ImVec2(q.x, q.y + th * std::clamp(c.wear[i], 0.f, 0.9f)), ImVec2(q.x + tw, q.y + th), IM_COL32(mix(90, 80, 240), mix(150, 200, 60), mix(240, 110, 50), 255), u * 0.15f);
        }
        if (c.stalled) word(omsi::ui::i18n::tr_lit("Motor apagado"), red);
    };
