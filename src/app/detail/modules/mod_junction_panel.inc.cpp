    // ---------------------------------------------------------------------------------------------------------------
    // The junction creator's panel. Before there is a crossing: three steps (type, roads, create). Afterwards: the
    // crossing's options in tabs, every change shown on the map at once, and Save always in sight at the bottom.
    // ---------------------------------------------------------------------------------------------------------------
    auto junc_draw_tab = [&]() {
        namespace i18n = omsi::ui::i18n;
        namespace th = omsi::ui::theme;
        auto& p = junc.prm;
        const auto picked = junc_picked_ids();
        const bool enough = picked.size() >= 2;
        junc.main_hov_arm = -1;
        junc.hov_street = 0;
        junc.streets_open = !junc.have;
        junc.turns_open = false;
        junc.hl_arm = junc.hl_li = -1;
        junc.hl_bit = 0;
        bool marks_changed = false, tex_changed = false, rules_changed = false;

        auto tip = [](const char* s) {
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
                ImGui::TextUnformatted(s);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        };
        auto note = [&](const char* s) {
            ImGui::PushStyleColor(ImGuiCol_Text, th::rgb(th::muted));
            ImGui::TextWrapped("%s", s);
            ImGui::PopStyleColor();
        };
        auto primary = [&](const char* s, const ImVec2& size) {
            ImGui::PushStyleColor(ImGuiCol_Button, th::rgb(th::accent));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, th::rgb(th::accent_hi));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, th::rgb(th::accent_lo));
            ImGui::PushStyleColor(ImGuiCol_Text, th::rgb(th::crust));
            const bool r = ImGui::Button(s, size);
            ImGui::PopStyleColor(4);
            return r;
        };
        // a numbered step: a round number and its title (a tick once it is done)
        auto step = [&](int n, const char* title, bool done) {
            ImGui::Dummy(ImVec2(0.f, 6.f));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 c0 = ImGui::GetCursorScreenPos();
            const float rad = ImGui::GetFontSize() * 0.75f;
            const ImVec2 c(c0.x + rad, c0.y + rad);
            dl->AddCircleFilled(c, rad, ImGui::GetColorU32(th::rgb(done ? th::success : th::accent)), 24);
            const ImU32 ink = ImGui::GetColorU32(th::rgb(th::crust));
            if (done) {
                dl->AddLine(ImVec2(c.x - rad * 0.42f, c.y + rad * 0.02f), ImVec2(c.x - rad * 0.08f, c.y + rad * 0.38f), ink, 2.2f);
                dl->AddLine(ImVec2(c.x - rad * 0.08f, c.y + rad * 0.38f), ImVec2(c.x + rad * 0.48f, c.y - rad * 0.34f), ink, 2.2f);
            } else {
                char t[8];
                std::snprintf(t, sizeof t, "%d", n);
                const ImVec2 ts = ImGui::CalcTextSize(t);
                dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), ink, t);
            }
            ImGui::Dummy(ImVec2(rad * 2.f, rad * 2.f));
            ImGui::SameLine();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + rad - ImGui::GetFontSize() * 0.5f);
            ImGui::TextUnformatted(title);
            ImGui::Dummy(ImVec2(0.f, 2.f));
        };
        // crossing / roundabout: a card with its drawing
        auto type_card = [&](const char* id, int kind, const char* name, const ImVec2& size) {
            const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y);
            const bool clicked = ImGui::InvisibleButton(id, size);
            const bool on = p.kind == kind, hov = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(a, b, ImGui::GetColorU32(th::rgb(on || hov ? th::surface_hi : th::surface)), 8.f);
            dl->AddRect(a, b, ImGui::GetColorU32(th::rgb(on ? th::accent : th::line)), 8.f, 0, on ? 2.f : 1.f);
            const float fs = ImGui::GetFontSize();
            const float h = size.y - fs - 18.f;
            const ImVec2 c(0.5f * (a.x + b.x), a.y + 7.f + h * 0.5f);
            const float hw = h * 0.5f, w = h * 0.15f;
            const ImU32 road = IM_COL32(112, 106, 100, 255), mark = IM_COL32(240, 232, 215, 255),
                        green = IM_COL32(120, 160, 98, 255);
            dl->AddRectFilled(ImVec2(c.x - hw * 1.5f, c.y - w), ImVec2(c.x + hw * 1.5f, c.y + w), road);
            dl->AddRectFilled(ImVec2(c.x - w, c.y - hw), ImVec2(c.x + w, c.y + hw), road);
            if (kind == 1) {
                dl->AddCircleFilled(c, h * 0.33f, road, 32);
                dl->AddCircleFilled(c, h * 0.15f, green, 24);
            } else {
                for (int k = -1; k <= 1; k += 2) { // zebras
                    for (int j = -1; j <= 1; ++j) {
                        const float o = static_cast<float>(j) * w * 0.62f, d = static_cast<float>(k) * w * 1.7f, s = w * 0.17f;
                        dl->AddRectFilled(ImVec2(c.x + d - w * 0.32f, c.y + o - s), ImVec2(c.x + d + w * 0.32f, c.y + o + s), mark);
                        dl->AddRectFilled(ImVec2(c.x + o - s, c.y + d - w * 0.32f), ImVec2(c.x + o + s, c.y + d + w * 0.32f), mark);
                    }
                }
            }
            for (int k = -1; k <= 1; k += 2) {
                const float d = static_cast<float>(k);
                dl->AddLine(ImVec2(c.x + d * hw * 0.85f, c.y), ImVec2(c.x + d * hw * 1.45f, c.y), mark, 1.4f);
                dl->AddLine(ImVec2(c.x, c.y + d * hw * 0.78f), ImVec2(c.x, c.y + d * hw * 0.98f), mark, 1.4f);
            }
            const ImVec2 ts = ImGui::CalcTextSize(name);
            dl->AddText(ImVec2(c.x - ts.x * 0.5f, b.y - fs - 7.f), ImGui::GetColorU32(th::rgb(on ? th::accent_hi : th::text)), name);
            return clicked && !on;
        };
        auto type_cards = [&](float h) {
            const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
            bool c = false;
            if (type_card("##jt0", 0, i18n::tr_lit("Cruce"), ImVec2(w, h))) {
                p.kind = 0;
                c = true;
            }
            ImGui::SameLine();
            if (type_card("##jt1", 1, i18n::tr_lit("Rotonda"), ImVec2(w, h))) {
                p.kind = 1;
                c = true;
            }
            return c;
        };
        // the crossing's streets, one per line with its x (under the mouse: outlined on the map), and "+" for one more
        auto streets_list = [&](const std::vector<std::int32_t> ids) {
            std::int32_t out = 0;
            if (!ids.empty()) ImGui::SetNextWindowSizeConstraints(ImVec2(0.f, 0.f), ImVec2(FLT_MAX, ImGui::GetFrameHeightWithSpacing() * 8.f));
            if (!ids.empty() && ImGui::BeginChild("##junc_roads", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)) {
                int n = 0;
                const bool over = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
                for (const auto id : ids) {
                    const map::SplineInst* s = nullptr;
                    for (const auto& q : edit_splines)
                        if (q.id == id) {
                            s = &q;
                            break;
                        }
                    ++n;
                    ImGui::PushID(id);
                    int no = n; // (once there is a crossing: as the map and the other lists count its roads)
                    if (junc.have) {
                        no = 0;
                        for (std::size_t k = 0; k < junc.last.arms.size(); ++k) {
                            const auto& a = junc.last.arms[k];
                            if (a.spline_id == id || std::find(a.member_ids.begin(), a.member_ids.end(), id) != a.member_ids.end()) no = static_cast<int>(k) + 1;
                        }
                    }
                    const ImVec2 at = ImGui::GetCursorScreenPos();
                    const float wide = ImGui::GetContentRegionAvail().x, bx = ImGui::GetCursorPosX() + wide - ImGui::GetFrameHeight();
                    if (over && ImGui::IsMouseHoveringRect(at, ImVec2(at.x + wide, at.y + ImGui::GetTextLineHeightWithSpacing()))) {
                        junc.hov_street = id;
                        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x - 3.f, at.y - 1.f), ImVec2(at.x + wide + 3.f, at.y + ImGui::GetTextLineHeight() + 2.f),
                                                                  ImGui::GetColorU32(th::rgb(th::surface_hi)), 4.f);
                    }
                    if (no > 0) ImGui::TextColored(th::rgb(th::accent), "%d", no);
                    else ImGui::TextDisabled("-");
                    ImGui::SameLine(32.f);
                    ImGui::PushClipRect(at, ImVec2(at.x + wide - ImGui::GetFrameHeight() - 6.f, at.y + ImGui::GetTextLineHeightWithSpacing()), true);
                    if (s) ImGui::TextUnformatted(omsi::path_utf8(s->sli_path.stem()).c_str());
                    else ImGui::TextDisabled("%s", i18n::tr_lit("(ya no está en el mapa)"));
                    ImGui::PopClipRect();
                    if (s && ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nid %d", omsi::path_utf8(s->sli_path).c_str(), id);
                    ImGui::SameLine(bx);
                    ImGui::BeginDisabled(junc.have && ids.size() <= 2);
                    if (ImGui::SmallButton("x")) out = id;
                    ImGui::EndDisabled();
                    tip(junc.have && ids.size() <= 2 ? i18n::tr_lit("Un cruce necesita al menos 2 calles.") : i18n::tr_lit("Sacar esta calle del cruce"));
                    ImGui::PopID();
                }
            }
            if (!ids.empty()) ImGui::EndChild();
            const bool on = junc.tex_pick_kind == 3;
            if (ImGui::Button(on ? i18n::tr_lit("Hacé clic en una calle del mapa...") : i18n::tr_lit("+ Agregar una calle"), ImVec2(-FLT_MIN, 0.f)))
                junc_street_pick(!on);
            tip(i18n::tr_lit("Después hacé clic en una calle del mapa y se suma al cruce. Esc cancela."));
            if (out != 0) junc_street_out(out);
        };
        // the roads picked; and the ways of adding one without Ctrl+click
        auto roads_picker = [&]() {
            streets_list(picked);
            if (picked.size() < 2) {
                ImGui::PushStyleColor(ImGuiCol_Text, th::rgb(th::warning));
                ImGui::TextWrapped("%s", picked.empty() ? i18n::tr_lit("Todavía no elegiste ninguna calle.")
                                                        : i18n::tr_lit("Falta al menos una calle más."));
                ImGui::PopStyleColor();
            }
            const bool can_add = selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size();
            const float full = ImGui::GetContentRegionAvail().x;
            ImGui::BeginDisabled(!can_add);
            if (ImGui::Button(i18n::tr_lit("+ Fijar la calle seleccionada"), ImVec2(full, 0.f)) && can_add) {
                const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                if (std::find(junc.added_ids.begin(), junc.added_ids.end(), s.id) == junc.added_ids.end())
                    junc.added_ids.push_back(s.id);
            }
            ImGui::EndDisabled();
            tip(i18n::tr_lit("Deja en la lista la calle seleccionada, para elegir la siguiente con un clic común."));
            const bool can_obj = selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size();
            ImGui::BeginDisabled(!can_obj);
            if (ImGui::Button(i18n::tr_lit("Tomar las calles de un semáforo u objeto"), ImVec2(full, 0.f)) && can_obj) {
                const auto& so = edit_objects[static_cast<std::size_t>(selected_object)];
                auto is_light = [](const map::MapObjectInst& o) {
                    const auto* sc = sco::load_sco(o.sco_path);
                    return sc && (sc->special == sco::ScoSpecial::TrafficLight || sc->traffic_lights_group.has_value());
                };
                // (a traffic light: the junction's middle is the middle of the lights standing round it)
                float cx = so.position.x, cy = so.position.y;
                if (is_light(so)) {
                    float sx = 0.f, sy = 0.f;
                    int nl = 0;
                    for (const auto& o : edit_objects) {
                        if (std::hypot(o.position.x - so.position.x, o.position.y - so.position.y) > 30.f || !is_light(o)) continue;
                        sx += o.position.x;
                        sy += o.position.y;
                        ++nl;
                    }
                    if (nl > 0) {
                        cx = sx / static_cast<float>(nl);
                        cy = sy / static_cast<float>(nl);
                    }
                }
                int added = 0, through = 0;
                for (const auto id : junc_streets_round(cx, cy, through))
                    if (std::find(junc.added_ids.begin(), junc.added_ids.end(), id) == junc.added_ids.end()) {
                        junc.added_ids.push_back(id);
                        ++added;
                    }
                char buf[256];
                std::snprintf(buf, sizeof buf, i18n::tr_lit("Se tomaron %d calles alrededor del objeto."), added);
                junc.msg = buf;
                if (through > 0) {
                    std::snprintf(buf, sizeof buf, i18n::tr_lit(" %d calles pasan de largo por el cruce: cortalas ahí para sumarlas."), through);
                    junc.msg += buf;
                }
                junc.msg_err = added < 2;
            }
            ImGui::EndDisabled();
            tip(i18n::tr_lit("Seleccioná un semáforo (o el objeto de un cruce) en el mapa: se toman todas las calles que "
                             "terminan a su alrededor, también las invisibles u onlyeditor con paths y las dibujadas sin paths."));
            if (!junc.added_ids.empty() && ImGui::SmallButton(i18n::tr_lit("Vaciar lista"))) junc.added_ids.clear();
            if (ImGui::Checkbox(i18n::tr_lit("Sumar también los carriles invisibles"), &junc.auto_lanes) &&
                junc.have)
                junc_generate(false, true);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Una calle hecha de varias splines (una por carril, invisibles u onlyeditor, o una calle "
                                                     "dibujada sin paths con los carriles encima) se toma como una sola calle del cruce. "
                                                     "Alcanza con elegir una de ellas."));
        };
        auto message = [&]() {
            if (junc.msg.empty()) return;
            ImGui::PushStyleColor(ImGuiCol_Text, th::rgb(junc.msg_err ? th::danger : th::success));
            ImGui::TextWrapped("%s", junc.msg.c_str());
            ImGui::PopStyleColor();
        };

        if (!junc.have) {
            // ---- nothing yet: three steps ----
            note(i18n::tr_lit("Une calles que terminan en un hueco: arma el asfalto, las veredas, la pintura y los carriles para el tránsito."));
            step(1, i18n::tr_lit("¿Qué querés crear?"), false);
            type_cards(118.f);
            step(2, i18n::tr_lit("Elegí las calles que se juntan"), enough);
            note(i18n::tr_lit("En el mapa, hacé Ctrl+clic en cada calle (2 o más) que termine alrededor del hueco."));
            roads_picker();
            step(3, i18n::tr_lit("Crealo"), false);
            ImGui::BeginDisabled(!enough);
            if (primary(p.kind == 1 ? i18n::tr_lit("Crear rotonda") : i18n::tr_lit("Crear cruce##go"), ImVec2(-FLT_MIN, 40.f)))
                junc_generate(false);
            ImGui::EndDisabled();
            note(i18n::tr_lit("Es una vista previa: después podés cambiar todo, y nada se guarda hasta que apretes Guardar."));
            message();
        } else {
            const auto& r = junc.last;
            // what this crossing has: only the options that can do something here are shown
        struct JuncHas {
            bool bus = true, bike = true, median = true, multi_in = true, two_way = true, across = true, multi_lane = true;
        } has;
            {
            const auto& R = junc.last;
            has = JuncHas{false, false, false, false, false, false, false};
            has.bike = R.bike_links > 0;
            for (const auto& a : R.arms) {
                has.median |= a.median;
                has.multi_in |= a.lanes_in >= 2;
                has.two_way |= a.lanes_in > 0 && a.lanes_out > 0;
                has.multi_lane |= a.lanes_in >= 2 || a.lanes_out >= 2;
                for (const auto mv : a.moves) has.across |= (mv & editor::kMoveAcross) != 0;
                for (const auto& l : a.lanes) has.bus |= l.bus;
            }
            for (const auto& o : p.lane_opts) {
                has.bus |= o.bus;
                has.bike |= o.bike;
            }
            for (const auto& o : p.arm_opts) {
                has.bike |= o.kind == 1;
                has.bus |= o.kind == 2;
            }
            if (p.kind == 1) has.across = false;
            }
            // ---- the type, and the tries so far ----
            if (type_cards(84.f)) junc_generate(false, true);
            {
                const bool can_undo = junc_hist_pos > 0;
                const bool can_redo = junc_hist_pos >= 0 && junc_hist_pos + 1 < static_cast<int>(junc_hist.size());
                const float w = (ImGui::GetContentRegionAvail().x - 2.f * ImGui::GetStyle().ItemSpacing.x) / 3.f;
                ImGui::BeginDisabled(!can_undo);
                if (ImGui::Button(i18n::tr_lit("Deshacer"), ImVec2(w, 0.f))) junc_undo();
                ImGui::EndDisabled();
                tip("Ctrl+Z");
                ImGui::SameLine();
                ImGui::BeginDisabled(!can_redo);
                if (ImGui::Button(i18n::tr_lit("Rehacer"), ImVec2(w, 0.f))) junc_redo();
                ImGui::EndDisabled();
                tip("Ctrl+Shift+Z");
                ImGui::SameLine();
                if (ImGui::Button(i18n::tr_lit("Otra versión"), ImVec2(w, 0.f))) junc_generate(true);
                tip(i18n::tr_lit("Otro intento con las opciones de ahora (cambia el radio de las esquinas / la rotonda)."));
            }
            // ---- its streets: any of them out, others in, and it is made again at once ----
            {
                char head[96];
                std::snprintf(head, sizeof head, "%s (%d)###%s", i18n::tr_lit("Calles del cruce"), static_cast<int>(junc.spline_ids.size()),
                              junc.edit_obj != 0 ? "jstreets_edit" : "jstreets");
                junc.streets_open = ImGui::CollapsingHeader(head, junc.edit_obj != 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0);
                if (junc.streets_open) {
                    streets_list(junc.spline_ids);
                    const bool can_add = selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size() &&
                                         std::find(junc.spline_ids.begin(), junc.spline_ids.end(), edit_splines[static_cast<std::size_t>(selected_spline)].id) ==
                                             junc.spline_ids.end();
                    if (can_add && ImGui::Button(i18n::tr_lit("+ Fijar la calle seleccionada"), ImVec2(-FLT_MIN, 0.f)))
                        junc_street_in(edit_splines[static_cast<std::size_t>(selected_spline)].id);
                    if (ImGui::Checkbox(i18n::tr_lit("Sumar también los carriles invisibles"), &junc.auto_lanes)) junc_generate(false, true);
                    tip(i18n::tr_lit("Una calle hecha de varias splines (una por carril, invisibles u onlyeditor, o una calle "
                                     "dibujada sin paths con los carriles encima) se toma como una sola calle del cruce. "
                                     "Alcanza con elegir una de ellas."));
                }
            }
            // ---- the options, in tabs; the bottom is for saving ----
            const float foot = ImGui::GetFrameHeightWithSpacing() * (junc.edit_obj != 0 ? 3.f : 2.f) + 40.f + ImGui::GetTextLineHeightWithSpacing() * 2.f;
            const float body = (std::max)(160.f, ImGui::GetContentRegionAvail().y - foot);
            if (ImGui::BeginChild("##junc_body", ImVec2(0.f, body), ImGuiChildFlags_None)) {
                if (ImGui::BeginTabBar("##junc_tabs", ImGuiTabBarFlags_FittingPolicyShrink)) {
                    auto tab = [&](const char* name, const char* id, auto&& draw) {
                        if (!ImGui::BeginTabItem((std::string(name) + "###" + id).c_str())) return;
                        if (ImGui::BeginChild(id, ImVec2(0.f, 0.f), ImGuiChildFlags_None)) draw();
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    };
                    tab(i18n::tr_lit("Estilo"), "jstyle", [&]() {
                        note(i18n::tr_lit("Empezá por uno de estos dos y después sacá o agregá lo que quieras."));
                        const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
                        if (ImGui::Button(i18n::tr_lit("Simple"), ImVec2(w, 30.f))) {
            p.crossings = true;
            p.stop_lines = true;
            p.raised_crossings = false;
            p.refuges = true;
            p.turn_islands = true;
            p.slip_lanes = false;
            p.island_style = 0;
            p.lane_arrows = false;
            p.yellow_kerbs = false;
            p.median_ext = true;
            p.lane_lines = true;
            p.give_way_marks = true;
            p.island_frames = false;
            p.turn_guides = false;
            p.edge_lines = false;
            p.yellow_box = false;
            p.splitters = true;
            p.zebra_islands = false;
            marks_changed = true;
        }
                        tip(i18n::tr_lit("Cebras, líneas de detención y placetas donde sobra lugar. Lo justo."));
                        ImGui::SameLine();
                        if (ImGui::Button(i18n::tr_lit("Con todos los detalles"), ImVec2(w, 30.f))) {
            p.crossings = true;
            p.stop_lines = true;
            p.raised_crossings = p.kind == 0;
            p.refuges = true;
            p.turn_islands = true;
            p.slip_lanes = true;
            p.island_style = 1;
            p.lane_arrows = true;
            p.yellow_kerbs = true;
            p.median_ext = true;
            p.lane_lines = true;
            p.give_way_marks = true;
            p.island_frames = true;
            p.turn_guides = true;
            p.edge_lines = true;
            p.splitters = true;
            p.zebra_islands = p.kind == 0;
            p.bus_paint = true;
            marks_changed = true;
        }
        tip(i18n::tr_lit("Cruce europeo completo: cebras elevadas, desvíos con isleta, placetas, flechas, líneas de carril y de borde, "
                         "ceda el paso y guías de giro. Después podés sacar lo que no quieras."));
                        if (ImGui::CollapsingHeader(i18n::tr_lit("Veredas y peatones"), ImGuiTreeNodeFlags_DefaultOpen)) {
                            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Veredas y cordón"), &p.sidewalks);
        tip(i18n::tr_lit("Veredas en las esquinas, con cordón, siguiendo las de las calles."));
                            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Conectar peatones"), &p.pedestrians);
        tip(i18n::tr_lit("Paths peatonales por cada esquina de vereda (de una calle a la siguiente)."));
                            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Pasos peatonales (cebra)"), &p.crossings);
        tip(i18n::tr_lit("Una senda peatonal pintada en cada boca y paths para que los peatones crucen la calle ahí."));
        if (p.crossings && p.kind == 0) {
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Cruces elevados"), &p.raised_crossings);
            tip(i18n::tr_lit("La senda peatonal sobre una meseta a la altura del cordón, con rampa a cada lado: el peatón cruza a nivel "
                             "de la vereda y los vehículos frenan. Desmarcalo si la calle se ve elevada."));
            if (p.refuges) { // (it moves the zebras over the islands: none without them)
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Cruzar por las isletas"), &p.zebra_islands);
                tip(i18n::tr_lit("Donde las isletas de las esquinas quedan a los costados de una calle, su cebra se corre hacia adentro y pasa "
                                 "por ellas: la isleta se abre y el peatón espera en el hueco, protegido. Solo donde por ahí pasa únicamente "
                                 "el tránsito de esa calle. La posición de cada cebra también se elige a mano en \"Corregir el perfil de cada calle\"."));
            }
        }
                        }
                        if (ImGui::CollapsingHeader(i18n::tr_lit("Isletas##jh"), ImGuiTreeNodeFlags_DefaultOpen)) {
        bool islands_on = false;
        if (p.kind == 0) {
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Placetas en el medio"), &p.refuges);
            tip(i18n::tr_lit("Donde ningún auto pasa (dejando su carril y medio metro a cada lado), pone una isla donde la gente espera al cruzar."));
            if (p.refuges) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Isletas de giro"), &p.turn_islands);
                tip(i18n::tr_lit("Las isletas llegan hasta las entradas: separan el carril que dobla del resto cuando las calles están lejos."));
            }
            if (has.multi_in) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Desvío separado"), &p.slip_lanes);
                tip(i18n::tr_lit("En calles con 2 o más carriles de entrada, el carril de la vereda solo dobla hacia ese lado y va aparte del resto, "
                                 "con una isleta que lo separa del cruce. Los que doblan no esperan detrás de los que siguen derecho."));
            }
            if (has.median) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Bulevar hasta el giro"), &p.median_ext);
                tip(i18n::tr_lit("El cantero central de una avenida sigue dentro del cruce mientras sus carriles van rectos (con punta amarilla)."));
            }
            islands_on = p.refuges || (has.multi_in && p.slip_lanes) || has.median;
        } else {
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Isletas partidoras"), &p.splitters);
            tip(i18n::tr_lit("En cada boca de la rotonda, una isleta entre la entrada y la salida (la entrada se abre un poco para hacerle lugar)."));
            islands_on = true; // (the roundabout's island)
        }
        if (islands_on) {
            {
                const char* st[3] = {i18n::tr_lit("Auto (elevada o pintada)"), i18n::tr_lit("Elevada (vereda y cordón)"), i18n::tr_lit("Pintada (rayada)")};
                ImGui::SetNextItemWidth(200.f);
                marks_changed |= ImGui::Combo(i18n::tr_lit("Tipo de isleta"), &p.island_style, st, 3);
                tip(i18n::tr_lit("Auto: elevada donde hay lugar para pararse, si no una zona pintada rayada donde no debe circular nadie."));
            }
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Cordón amarillo en isletas"), &p.yellow_kerbs);
            tip(i18n::tr_lit("El cordón de las isletas y de las puntas de los bulevares pintado de amarillo (prohibido detenerse)."));
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Borde pintado"), &p.island_frames);
            tip(i18n::tr_lit("Una línea blanca pintada alrededor de cada isleta elevada."));
        }
                        }
                        if (ImGui::CollapsingHeader(i18n::tr_lit("Pintura de la calle"))) {
            if (ImGui::Checkbox(i18n::tr_lit("Estilo británico"), &p.british)) {
                marks_changed = true;
                if (p.british) {
                    p.stop_lines = p.give_way_marks = true;
                    p.centre_yellow = p.guides_yellow = p.corner_zigzag = false;
                }
                p.signals.yellow = p.british ? 3.f : 2.f, p.signals.red_yellow = p.british ? 2.f : 1.f, p.signals.far_side = p.british;
            }
            tip(i18n::tr_lit("Como en el Reino Unido: sin semáforo, la calle menor cede el paso con doble línea cortada y un triángulo, y la principal no lleva línea. Con semáforo, la senda peatonal son dos filas de puntos."));
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Línea de detención"), &p.stop_lines);
            tip(i18n::tr_lit("Una línea blanca sobre los carriles que entran, donde frenan los vehículos (antes de la cebra). En las rotondas, línea de ceda el paso."));
            if (p.kind == 1 || (has.multi_in && p.slip_lanes)) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Ceda el paso pintado"), &p.give_way_marks);
                tip(i18n::tr_lit("Triángulos blancos (dientes de tiburón) donde un desvío se une a la otra calle y en las entradas de las rotondas."));
            }
            if (p.kind == 0) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Flechas en los carriles"), &p.lane_arrows);
                tip(i18n::tr_lit("Flechas pintadas en cada carril que entra (sus giros)."));
                if (has.multi_lane) {
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Líneas de carril"), &p.lane_lines);
                    tip(i18n::tr_lit("Líneas entre los carriles dentro del cruce, hasta donde empiezan los giros (calles alejadas)."));
                }
                if (has.two_way) {
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Línea central amarilla"), &p.centre_yellow);
                    tip(i18n::tr_lit("La línea entre los dos sentidos doble y amarilla (si no, blanca)."));
                }
                if (has.across) {
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Guías de giro"), &p.turn_guides);
                    tip(i18n::tr_lit("Línea punteada por el lado de afuera de cada giro que cruza el medio: por dónde pasan los autos."));
                    if (p.turn_guides) {
                        marks_changed |= ImGui::Checkbox(i18n::tr_lit("amarillas"), &p.guides_yellow);
                        tip(i18n::tr_lit("Las guías de giro en amarillo en vez de blanco."));
                    }
                }
                // the kerbs at the corners: a plain edge line or a zigzag (one or the other), white or yellow
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Línea de borde"), &p.edge_lines);
                tip(i18n::tr_lit("Línea blanca a medio metro del cordón en las esquinas."));
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Zigzag en las esquinas"), &p.corner_zigzag);
                tip(i18n::tr_lit("Línea en zigzag junto al cordón de cada esquina: prohibido detenerse o estacionar ahí (en vez de la línea de borde)."));
                if (p.edge_lines || p.corner_zigzag) {
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Bordes amarillos"), &p.edge_yellow);
                    tip(i18n::tr_lit("La línea de borde y el zigzag de las esquinas en amarillo."));
                }
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Cuadro amarillo"), &p.yellow_box);
                tip(i18n::tr_lit("Cuadrícula amarilla en el medio del cruce: no detenerse ahí (no bloquear el cruce)."));
                ImGui::TextDisabled("%s", i18n::tr_lit("Las líneas nunca se pisan: una guía se corta antes de cruzar otra línea."));
            }
            if (has.bike) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Ciclovía roja"), &p.bike_red);
                tip(i18n::tr_lit("Las ciclovías pintadas de rojo en vez de verde."));
            }
            if (has.bus) {
                marks_changed |= ImGui::Checkbox(i18n::tr_lit("Metrobús pintado"), &p.bus_paint);
                tip(i18n::tr_lit("Los carriles exclusivos de colectivos pintados de rojo a través del cruce."));
                if (p.kind == 0) {
                    marks_changed |= ImGui::Checkbox(i18n::tr_lit("Sin giro cruzando el metrobús"), &p.bus_no_across);
                    tip(i18n::tr_lit("En una avenida con metrobús en el medio, los autos no doblan cruzándolo (como en Juan B. Justo o 9 de Julio)."));
                }
            }
            if (!has.bike || !has.bus)
                ImGui::TextDisabled("%s", i18n::tr_lit("Ciclovía o metrobús: marcá el carril en \"Carriles y vehículos...\" o la calle entera en \"Corregir el perfil de cada calle\"."));
                        }
                        if (ImGui::CollapsingHeader(i18n::tr_lit("Árboles y faroles"))) {
        if (has.median || p.kind == 1) {
            marks_changed |= ImGui::Checkbox(i18n::tr_lit("Césped"), &p.grass);
            tip(i18n::tr_lit("Césped sobre los bulevares y la isleta central de las rotondas."));
        }
        marks_changed |= ImGui::Checkbox(i18n::tr_lit("Árboles"), &p.trees);
        tip(i18n::tr_lit("Árboles en el centro de la rotonda, sobre los bulevares, en las isletas grandes y en las veredas anchas "
                         "(objetos de OMSI: Trees_MC)."));
        marks_changed |= ImGui::Checkbox(i18n::tr_lit("Faroles"), &p.lamps);
        tip(i18n::tr_lit("Un poste de luz en cada esquina (y cada 25 m alrededor de una rotonda), sobre la vereda junto al cordón."));
        if (p.lamps) {
            bool lamp_changed = false;
            const char* ls[4] = {i18n::tr_lit("Poste de luz"), i18n::tr_lit("Poste alto (avenida)"), i18n::tr_lit("Farol a gas"),
                                 i18n::tr_lit("Objeto elegido")};
            ImGui::SetNextItemWidth(170.f);
            lamp_changed |= ImGui::Combo(i18n::tr_lit("Tipo de farol"), &junc.lamp_style, ls, 4);
            tip(i18n::tr_lit("Poste de luz: Streetobjects_MC (strlt_gwg_70s_1). Poste alto: strlt_str_ufo_big12. Farol a gas: "
                             "Streetobjects_RUE. Objeto elegido: el .sco que tomes del mapa con el botón de al lado."));
            const bool can_take = selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size() &&
                                  edit_objects[static_cast<std::size_t>(selected_object)].id != junc.preview_obj;
            ImGui::BeginDisabled(!can_take);
            if (ImGui::SmallButton(i18n::tr_lit("Usar el seleccionado")) && can_take) {
                junc.lamp_custom = edit_objects[static_cast<std::size_t>(selected_object)].sco_path;
                junc.lamp_style = 3;
                lamp_changed = true;
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", i18n::tr_lit("Seleccioná un farol / poste de luz en el mapa (herramienta Objeto) y usalo para el cruce."));
            if (junc.lamp_style == 3)
                ImGui::TextDisabled("%s", junc.lamp_custom.empty() ? i18n::tr_lit("(ningún objeto elegido)")
                                                                   : junc.lamp_custom.filename().string().c_str());
            lamp_changed |= ImGui::Checkbox(i18n::tr_lit("Girar 180°"), &junc.lamp_flip);
            tip(i18n::tr_lit("Para un poste cuyo brazo quedó mirando a la vereda en vez de a la calle."));
            if (lamp_changed && junc.have && junc.preview_obj != 0) {
                // only the props again (the crossing's model stays)
                for (const auto pid : junc.preview_props) junc_remove_obj(pid);
                junc.preview_props = junc_spawn_props(junc.last, junc.preview_obj, false);
            }
        }
                        }
                    });
                    tab(i18n::tr_lit("Calles"), "jroads", [&]() {
                        note(r.right_hand ? i18n::tr_lit("Tránsito por la derecha (leído de las calles)")
                                          : i18n::tr_lit("Tránsito por la izquierda (leído de las calles)"));
            if (ImGui::BeginTable("##junc_arms", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
                ImGui::TableSetupColumn(i18n::tr_lit("Calle"), ImGuiTableColumnFlags_WidthStretch, 2.6f);
                ImGui::TableSetupColumn(i18n::tr_lit("Entran"));
                ImGui::TableSetupColumn(i18n::tr_lit("Salen"));
                ImGui::TableSetupColumn(i18n::tr_lit("Peat."));
                ImGui::TableSetupColumn(i18n::tr_lit("Ancho"));
                ImGui::TableHeadersRow();
                int road_no = 0;
                for (const auto& a : r.arms) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("%d. %s", ++road_no, a.sli_name.c_str());
                    tip(a.sli_name.c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%d", a.lanes_in);
                    ImGui::TableSetColumnIndex(2);
                    ImGui::Text("%d", a.lanes_out);
                    ImGui::TableSetColumnIndex(3);
                    ImGui::Text("%d", a.peds);
                    ImGui::TableSetColumnIndex(4);
                    ImGui::Text("%.1f m", a.road_width);
                }
                ImGui::EndTable();
            }
                        if (p.kind == 0 && r.arms.size() >= 3) {
                            ImGui::Spacing();
            const auto& ra = junc.last.arms;
            ImGui::TextUnformatted(i18n::tr_lit("Calle principal:"));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Marcá las dos calles de la avenida que sigue de largo (los números del mapa). "
                                                     "Mantiene su ancho de una boca a la otra: los cordones siguen sus bordes, las "
                                                     "esquinas de las calles laterales no se meten en ella y sus carriles van rectos "
                                                     "aunque la calle doble."));
            bool main_changed = false;
            for (std::size_t ai = 0; ai < ra.size(); ++ai) {
                const auto& a = ra[ai];
                bool on = std::find(p.main_roads.begin(), p.main_roads.end(), a.spline_id) != p.main_roads.end();
                char lbl[48];
                std::snprintf(lbl, sizeof lbl, "%d##junc_main%d", static_cast<int>(ai + 1), static_cast<int>(ai));
                ImGui::SameLine();
                if (ImGui::Checkbox(lbl, &on)) {
                    p.main_roads.erase(std::remove(p.main_roads.begin(), p.main_roads.end(), a.spline_id), p.main_roads.end());
                    if (on) {
                        p.main_roads.push_back(a.spline_id);
                        if (p.main_roads.size() > 2) p.main_roads.erase(p.main_roads.begin()); // (two: the oldest goes)
                    }
                    main_changed = true;
                }
                if (ImGui::IsItemHovered()) {
                    junc.main_hov_arm = static_cast<int>(ai);
                    ImGui::SetTooltip("%s", a.sli_name.c_str());
                }
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(p.main_roads.empty());
            if (ImGui::SmallButton(i18n::tr_lit("Ninguna##junc_main_none"))) {
                p.main_roads.clear();
                main_changed = true;
            }
            ImGui::EndDisabled();
            if (p.main_roads.size() == 1) ImGui::TextDisabled("%s", i18n::tr_lit("Marcá la otra calle de la avenida."));
            if (main_changed && (p.main_roads.size() != 1)) junc_generate(false, true);
                        }
                        if (junc.auto_lanes_added > 0)
                            ImGui::TextDisabled(i18n::tr_lit("Se sumaron %d splines de carriles."), junc.auto_lanes_added);
            if (ImGui::TreeNodeEx(i18n::tr_lit("Corregir el perfil de cada calle"))) {
                ImGui::TextDisabled("%s", i18n::tr_lit("Si una calle se leyó mal (vereda lejos de la calle, bulevar que no es, ciclovía, "
                                                       "metrobús...), corregila acá. Medidas en metros desde el centro de la calle, "
                                                       "mirando hacia afuera del cruce (izquierda negativo). 0 = automático."));
                bool arm_changed = false;
                for (std::size_t ai = 0; ai < r.arms.size(); ++ai) {
                    const auto& a = r.arms[ai];
                    ImGui::PushID(static_cast<int>(ai) + 7000);
                    auto& ops = junc.prm.arm_opts;
                    auto it = std::find_if(ops.begin(), ops.end(), [&](const editor::JunctionArmOpt& o) { return o.spline_id == a.spline_id; });
                    editor::JunctionArmOpt cur = it != ops.end() ? *it : editor::JunctionArmOpt{};
                    cur.spline_id = a.spline_id;
                    const editor::JunctionArmOpt before = cur;
                    ImGui::SeparatorText(a.sli_name.c_str());
                    const char* kinds[4] = {i18n::tr_lit("Calle"), i18n::tr_lit("Ciclovía / bicisenda"), i18n::tr_lit("Metrobús / carril bus"),
                                            i18n::tr_lit("Ignorar (no es calle)")};
                    ImGui::SetNextItemWidth(170.f);
                    ImGui::Combo(i18n::tr_lit("Tipo##ak"), &cur.kind, kinds, 4);
                    ImGui::SameLine();
                    const char* meds[3] = {i18n::tr_lit("Automático"), i18n::tr_lit("Sin bulevar"), i18n::tr_lit("Con bulevar")};
                    ImGui::SetNextItemWidth(130.f);
                    ImGui::Combo(i18n::tr_lit("Bulevar##am"), &cur.median, meds, 3);
                    ImGui::TextDisabled(i18n::tr_lit("Leído: calzada %.1f / %.1f   vereda %.1f / %.1f%s"), a.u_l, a.u_r, a.side_l, a.side_r,
                                        a.median ? i18n::tr_lit("   bulevar") : "");
                    ImGui::SetNextItemWidth(200.f);
                    float road[2] = {cur.road_l, cur.road_r};
                    if (ImGui::DragFloat2(i18n::tr_lit("Calzada izq / der##ar"), road, 0.05f, -40.f, 40.f, "%.2f")) {
                        cur.road_l = (std::min)(road[0], 0.f);
                        cur.road_r = (std::max)(road[1], 0.f);
                    }
                    ImGui::SetNextItemWidth(200.f);
                    float side[2] = {cur.side_l, cur.side_r};
                    if (ImGui::DragFloat2(i18n::tr_lit("Vereda hasta izq / der##as"), side, 0.05f, -60.f, 60.f, "%.2f")) {
                        cur.side_l = (std::min)(side[0], 0.f);
                        cur.side_r = (std::max)(side[1], 0.f);
                    }
                    if (cur.median == 2) {
                        ImGui::SetNextItemWidth(200.f);
                        float med[2] = {cur.med_l, cur.med_r};
                        if (cur.med_l == 0.f && cur.med_r == 0.f && a.median) {
                            med[0] = a.med_l;
                            med[1] = a.med_r;
                        }
                        if (ImGui::DragFloat2(i18n::tr_lit("Bulevar desde / hasta##amd"), med, 0.05f, -40.f, 40.f, "%.2f")) {
                            cur.med_l = med[0];
                            cur.med_r = (std::max)(med[1], med[0] + 0.3f);
                        }
                    }
                    // where its zebra goes: automatic, none, or this far in from the mouth (round the corner it may pass
                    // over the islands; it stops short where the kerbs turn away)
                    if (p.crossings) {
                        int zm = cur.zebra_dep < 0.f ? 1 : cur.zebra_dep > 0.f ? 2 : 0;
                        const char* zms[3] = {i18n::tr_lit("Automática"), i18n::tr_lit("Sin cebra"), i18n::tr_lit("A mano")};
                        ImGui::SetNextItemWidth(130.f);
                        if (ImGui::Combo(i18n::tr_lit("Cebra##az"), &zm, zms, 3))
                            cur.zebra_dep = zm == 0 ? 0.f : zm == 1 ? -1.f : (a.zebra_dep > 0.f ? a.zebra_dep : 2.5f);
                        if (zm == 2) {
                            ImGui::SameLine();
                            ImGui::SetNextItemWidth(150.f);
                            float zd = cur.zebra_dep;
                            if (ImGui::SliderFloat(i18n::tr_lit("m desde la boca##azd"), &zd, 2.4f, 18.f, "%.1f")) cur.zebra_dep = zd;
                        }
                        if (a.zebra_dep > 0.f) {
                            ImGui::SameLine();
                            ImGui::TextDisabled(i18n::tr_lit("(ahora a %.1f m)"), a.zebra_dep);
                        }
                    }
                    {
                        // an extra lane in at the mouth: a turn pocket (2 + 2 -> 1 + 3), a metrobus exit (1 + 1 -> 1 + 2)
                        const char* pks[3] = {i18n::tr_lit("Sin carril extra"), i18n::tr_lit("Carril extra para doblar (2+2 → 1+3)"),
                                              i18n::tr_lit("Salida del metrobús (1+1 → 1+2)")};
                        ImGui::SetNextItemWidth(230.f);
                        ImGui::Combo(i18n::tr_lit("Carril extra##apk"), &cur.pocket, pks, 3);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s", i18n::tr_lit("Al entrar al cruce, el carril del medio se abre en dos: uno sigue y el otro solo dobla "
                                                                 "cruzando, ocupando el lugar del carril de salida de al lado (que no recibe tránsito acá). "
                                                                 "En el metrobús, el carril de colectivos se abre en el metrobús que sigue y una salida "
                                                                 "para los colectivos que doblan."));
                    }
                    if (ImGui::SmallButton(i18n::tr_lit("Automático##arst"))) cur = editor::JunctionArmOpt{a.spline_id};
                    const bool changed = cur.kind != before.kind || cur.median != before.median || cur.med_l != before.med_l ||
                                         cur.med_r != before.med_r || cur.road_l != before.road_l || cur.road_r != before.road_r ||
                                         cur.side_l != before.side_l || cur.side_r != before.side_r || cur.zebra_dep != before.zebra_dep ||
                                         cur.pocket != before.pocket;
                    if (changed) {
                        if (it != ops.end()) *it = cur;
                        else ops.push_back(cur);
                        arm_changed = true;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
                if (arm_changed) junc_generate(false, true);
            }
                    });
                    tab(i18n::tr_lit("Carriles"), "jlanes", [&]() {
                        bool any_moves = false;
                        for (const auto& a : r.arms) any_moves |= !a.moves.empty();
                        if (any_moves) {
                junc.turns_open = true;
                note(i18n::tr_lit("Cada calle, sus carriles de izquierda a derecha (como los ve el conductor)."));
                const std::uint8_t bit_left = r.right_hand ? editor::kMoveAcross : editor::kMoveKerb;
                const std::uint8_t bit_right = r.right_hand ? editor::kMoveKerb : editor::kMoveAcross;
                for (std::size_t ai = 0; ai < r.arms.size(); ++ai) {
                    const auto& a = r.arms[ai];
                    if (a.moves.empty()) continue;
                    ImGui::PushID(static_cast<int>(ai));
                    ImGui::Text("%d. %s", static_cast<int>(ai + 1), a.sli_name.c_str());
                    if (ImGui::IsItemHovered()) junc.hl_arm = static_cast<int>(ai);
                    const int nl = static_cast<int>(a.moves.size());
                    auto rule_it = std::find_if(p.lane_rules.begin(), p.lane_rules.end(),
                                                [&](const editor::JunctionLaneRule& x) { return x.spline_id == a.spline_id; });
                    const bool custom = rule_it != p.lane_rules.end();
                    ImGui::SameLine();
                    ImGui::BeginDisabled(!custom);
                    if (ImGui::SmallButton(i18n::tr_lit("Auto")) && custom) {
                        p.lane_rules.erase(rule_it);
                        rules_changed = true;
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", i18n::tr_lit("Regla automática: el carril de la derecha dobla a la derecha, el de la "
                                                             "izquierda a la izquierda y los del medio siguen derecho."));
                    for (int vi = 0; vi < nl && !rules_changed; ++vi) {
                        // kerb side first in the result: the kerb is on the right in right-hand traffic
                        const int li = r.right_hand ? nl - 1 - vi : vi;
                        const std::uint8_t m = a.moves[static_cast<std::size_t>(li)];
                        ImGui::PushID(li);
                        ImGui::BeginGroup();
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextDisabled(i18n::tr_lit("Carril %d"), vi + 1);
                        struct Tg {
                            const char* label;
                            std::uint8_t bit;
                        };
                        const Tg tg[3] = {{i18n::tr_lit("Izq."), bit_left},
                                          {i18n::tr_lit("Recto"), editor::kMoveStraight},
                                          {i18n::tr_lit("Der."), bit_right}};
                        for (const auto& t : tg) {
                            if (!(a.moves_possible & t.bit)) continue;
                            bool on = (m & t.bit) != 0;
                            // an arrow as painted on the lane: lit when the lane may go there
                            ImGui::SameLine();
                            ImGui::PushID(t.bit);
                            if (on) {
                                ImGui::PushStyleColor(ImGuiCol_Button, th::rgb(th::accent));
                                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, th::rgb(th::accent_hi));
                                ImGui::PushStyleColor(ImGuiCol_Text, th::rgb(th::crust));
                            }
                            const float ah = ImGui::GetFrameHeight();
                            const bool clicked = ImGui::ArrowButtonEx("##mv", t.bit == bit_left    ? ImGuiDir_Left
                                                                              : t.bit == bit_right ? ImGuiDir_Right
                                                                                                   : ImGuiDir_Up,
                                                                      ImVec2(ah * 1.35f, ah));
                            if (on) ImGui::PopStyleColor(3);
                            ImGui::PopID();
                            if (clicked) on = !on;
                            tip(t.label);
                            if (ImGui::IsItemHovered()) {
                                junc.hl_arm = static_cast<int>(ai);
                                junc.hl_li = li;
                                junc.hl_bit = t.bit;
                            }
                            if (clicked) {
                                std::uint8_t nm = on ? static_cast<std::uint8_t>(m | t.bit) : static_cast<std::uint8_t>(m & ~t.bit);
                                if (nm == 0) nm = editor::kMoveNone; // (a lane may lead nowhere: no link from it)
                                if (rule_it == p.lane_rules.end()) {
                                    p.lane_rules.push_back({a.spline_id, a.moves});
                                    rule_it = p.lane_rules.end() - 1;
                                }
                                rule_it->moves = a.moves;
                                rule_it->moves[static_cast<std::size_t>(li)] = nm;
                                rules_changed = true;
                            }
                        }
                        if (static_cast<std::size_t>(li) < a.in_sli.size()) {
                            const bool open = junc.pick_win && junc.pick_arm == static_cast<int>(ai) &&
                                              junc.pick_sli == a.in_sli[static_cast<std::size_t>(li)];
                            ImGui::SameLine();
                            if (ImGui::Button(open ? i18n::tr_lit("Destino <") : i18n::tr_lit("Destino..."))) {
                                junc.pick_win = !open;
                                junc.pick_arm = static_cast<int>(ai);
                                junc.pick_sli = a.in_sli[static_cast<std::size_t>(li)];
                            }
                            if (ImGui::IsItemHovered())
                                ImGui::SetTooltip("%s", i18n::tr_lit("Elegir a qué carriles de cada calle se une este carril."));
                        }
                        ImGui::EndGroup();
                        if (ImGui::IsItemHovered() && junc.hl_li < 0) {
                            junc.hl_arm = static_cast<int>(ai);
                            junc.hl_li = li;
                        }
                        ImGui::PopID();
                    }
                    ImGui::PopID();
                    if (rules_changed) break;
                }
                            ImGui::Spacing();
                        }
                        if (ImGui::Button(i18n::tr_lit("Ancho y vehículos de cada carril..."), ImVec2(-FLT_MIN, 0.f)))
                            junc.lanes_win = !junc.lanes_win;
                        tip(i18n::tr_lit("Ventana con los paths de cada calle: ancho y tipo de vehículo (ailists) de sus uniones."));
                        if (!p.lane_opts.empty())
                            ImGui::TextDisabled(i18n::tr_lit("%d paths con opciones"), static_cast<int>(p.lane_opts.size()));
                    });
                    if (p.kind == 0) tab(i18n::tr_lit("Semáforos"), "jlights", [&]() { junc_draw_signals(); });
                    tab(i18n::tr_lit("Forma"), "jshape", [&]() {
        ImGui::SetNextItemWidth(160.f);
        junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Altura del cruce (m)"), &p.z_offset, -1.f, 1.f, "%.2f");
        tip(i18n::tr_lit("Sube o baja todo el cruce (calzada, marcas y paths) si quedó más alto o más bajo que las calles. Ctrl+click para escribir el valor."));
        ImGui::SetNextItemWidth(160.f);
        if (p.kind == 0) {
            if (ImGui::Checkbox(i18n::tr_lit("Esquinas según la foto aérea"), &junc.aerial)) {
                junc.aerial_none = false;
                if (!junc.aerial) p.corner_radii.clear();
                else if (junc.have) junc.aerial_none = !junc_read_aerial(junc.last);
                if (junc.have && !junc.aerial_none) junc_generate(false, true);
            }
            tip(i18n::tr_lit("Lee el radio de cada esquina en la foto aérea del tile, o en la foto de cerca de este cruce si la bajás acá."));
            if (junc.have) {
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##jphoto", map::satellite_provider_label(junc.photo_from))) {
                    for (const auto& s : map::aerial_sources())
                        if (s.whole_maps && ImGui::Selectable(map::satellite_provider_label(s.id), s.id == junc.photo_from)) junc.photo_from = s.id;
                    ImGui::EndCombo();
                }
                if (const auto* s = map::aerial_source(junc.photo_from); s && s->unofficial)
                    tip(i18n::tr_lit("Acceso no oficial: los términos de su dueño no lo permiten. Usalo bajo tu responsabilidad."));
                const bool busy = junc.photo && junc.photo->st == 0;
                ImGui::BeginDisabled(busy);
                if (ImGui::Button(busy ? i18n::tr_lit("Bajando la foto...") : i18n::tr_lit("Bajar foto de cerca y ajustar"), ImVec2(-FLT_MIN, 0.f)))
                    junc.aerial_none = !junc_get_photo();
                ImGui::EndDisabled();
                if (junc.photo && junc.photo_new && junc.photo->st != 0) {
                    junc.photo_new = false;
                    junc.aerial = true;
                    junc.aerial_none = junc.photo->st == 2 || !junc_read_aerial(junc.last);
                    if (!junc.aerial_none) junc_generate(false, true);
                }
            }
            if (junc.aerial_none)
                ImGui::TextDisabled("%s", i18n::tr_lit("No hay foto aérea acá, o no se distinguen las esquinas."));
            ImGui::SetNextItemWidth(160.f);
            junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Radio de esquina (m)"), &p.corner_radius, 1.f, 30.f, "%.1f");
            if (junc.have && !junc.last.corners.empty() && ImGui::TreeNode(i18n::tr_lit("Radio de cada esquina"))) {
                const std::size_t nc = junc.last.corners.size();
                if (p.corner_radii.size() < nc) p.corner_radii.resize(nc, 0.f);
                for (std::size_t ci = 0; ci < nc; ++ci) {
                    ImGui::PushID(static_cast<int>(ci));
                    float v = p.corner_radii[ci] > 0.f ? p.corner_radii[ci] : p.corner_radius;
                    ImGui::SetNextItemWidth(140.f);
                    char lbl[64];
                    std::snprintf(lbl, sizeof(lbl), i18n::tr_lit("Esquina %d (m)"), static_cast<int>(ci + 1));
                    if (ImGui::SliderFloat(lbl, &v, 1.f, 30.f, "%.1f")) {
                        p.corner_radii[ci] = v;
                        if (ci < p.corner_kerbs.size()) p.corner_kerbs[ci].clear(); // (round again)
                        junc.live_dirty = true;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
        } else {
            junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Radio rotonda (m)"), &p.ring_radius, 3.5f, 45.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Ancho del anillo (m)"), &p.ring_width, 2.5f, 14.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Abocinado (m)"), &p.flare, 1.f, 15.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            junc.live_dirty |= ImGui::SliderInt(i18n::tr_lit("Carriles del anillo"), &p.ring_lanes, 1, 3);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Cuántos carriles tiene el anillo. Al entrar, los carriles de la derecha van al "
                                                     "carril de afuera y los de la izquierda al de adentro; de cualquier carril se "
                                                     "puede salir en cualquier calle."));
            ImGui::TextDisabled(i18n::tr_lit("Carril del anillo: %.1f m   Centro: radio %.1f m"),
                                p.ring_width / static_cast<float>((std::max)(1, p.ring_lanes)), (std::max)(1.5f, p.ring_radius - p.ring_width));
            if (ImGui::Checkbox(i18n::tr_lit("Mini rotonda (domo pintado, se puede pisar)"), &p.dome) && junc.have) junc_generate(false, true);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Como en Londres: el centro es un domo blanco bajo, de la altura de un cordón."));
        }
        ImGui::SetNextItemWidth(160.f);
        junc.live_dirty |= ImGui::SliderFloat(i18n::tr_lit("Escala de textura"), &p.texture_scale, 0.25f, 4.f, "%.2f");
        if (ImGui::TreeNodeEx(i18n::tr_lit("Texturas"), 0)) {
            const char* names[4] = {i18n::tr_lit("Calle"), i18n::tr_lit("Vereda"), i18n::tr_lit("Bordillo"),
                                    i18n::tr_lit("Centro de rotonda")};
            for (int sl = 0; sl < 4; ++sl) {
                if (sl == 3 && p.kind != 1) continue;
                ImGui::PushID(sl);
                auto& f = junc_tex_field(sl);
                ImGui::TextUnformatted(names[sl]);
                ImGui::SameLine(120.f);
                const std::string cur = f.empty() ? std::string(i18n::tr_lit("(de la calle)")) : f.filename().string();
                ImGui::TextDisabled("%s", cur.c_str());
                ImGui::SameLine();
                const bool on_sco = junc.tex_pick_kind == 1 && junc.tex_pick_slot == sl;
                const bool on_sli = junc.tex_pick_kind == 2 && junc.tex_pick_slot == sl;
                if (ImGui::SmallButton(on_sco ? "[.sco]" : ".sco")) {
                    junc.tex_pick_kind = on_sco ? 0 : 1;
                    junc.tex_pick_slot = sl;
                    if (!on_sco) panel.set_status(i18n::tr_lit("Pick textura: click sobre un .sco"));
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Tomar la textura de un objeto .sco del mapa (clic en él)"));
                ImGui::SameLine();
                if (ImGui::SmallButton(on_sli ? "[.sli]" : ".sli")) {
                    junc.tex_pick_kind = on_sli ? 0 : 2;
                    junc.tex_pick_slot = sl;
                    if (!on_sli) panel.set_status(i18n::tr_lit("Pick textura: click sobre un .sli"));
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Tomar la textura de una spline .sli del mapa (clic en ella)"));
                if (!f.empty()) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("x")) {
                        f.clear();
                        tex_changed = true;
                    }
                }
                ImGui::PopID();
            }
            if (junc.tex_list_open) {
                ImGui::Separator();
                ImGui::Text(i18n::tr_lit("Texturas de %s -> %s"), junc.tex_src.c_str(), names[junc.tex_list_slot]);
                if (junc.tex_list.empty()) ImGui::TextDisabled("%s", i18n::tr_lit("Sin texturas resolubles"));
                if (ImGui::BeginChild("##junc_tex_list", ImVec2(0.f, (std::min)(260.f, 46.f * static_cast<float>(junc.tex_list.size()) + 8.f)), true)) {
                    for (std::size_t i = 0; i < junc.tex_list.size(); ++i) {
                        ImGui::PushID(static_cast<int>(i));
                        const auto gpu = mesh_tex_thumb(junc.tex_list[i]);
                        if (gpu) {
                            ImGui::Image(static_cast<ImTextureID>(gpu), ImVec2(40.f, 40.f));
                            ImGui::SameLine();
                        }
                        if (ImGui::Selectable(junc.tex_list[i].filename().string().c_str(), false, 0, ImVec2(0.f, gpu ? 40.f : 0.f))) {
                            junc_tex_field(junc.tex_list_slot) = junc.tex_list[i];
                            junc.tex_list_open = false;
                            tex_changed = true;
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
                if (ImGui::SmallButton(i18n::tr_lit("Cerrar"))) junc.tex_list_open = false;
            }
            ImGui::TreePop();
        }
            std::vector<std::string> names;
            for (std::size_t i = 0; i < junc.last.arms.size(); ++i)
                names.push_back(std::to_string(i + 1) + ". " + junc.last.arms[i].sli_name);
            p.texture_arm = (std::clamp)(p.texture_arm, 0, static_cast<int>(names.size()) - 1);
            ImGui::SetNextItemWidth(220.f);
            if (ImGui::BeginCombo(i18n::tr_lit("Textura de la calle"), names[static_cast<std::size_t>(p.texture_arm)].c_str())) {
                for (int i = 0; i < static_cast<int>(names.size()); ++i)
                    if (ImGui::Selectable(names[static_cast<std::size_t>(i)].c_str(), i == p.texture_arm)) {
                        p.texture_arm = i;
                        tex_changed = true;
                    }
                ImGui::EndCombo();
            }
                        if (ImGui::CollapsingHeader(i18n::tr_lit("Vista##jh"), ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::Checkbox(i18n::tr_lit("Ocultar modelo 3D"), &junc.hide_model)) junc_apply_hide();
                ImGui::SameLine();
                ImGui::Checkbox(i18n::tr_lit("Ver ancho real de los paths"), &junc.show_width);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", i18n::tr_lit("Cada path del cruce con su ancho. Con semáforos se pintan del color de su luz."));
                ImGui::Checkbox(i18n::tr_lit("Manijas (radios, centro, esquinas)"), &junc.gizmos);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", i18n::tr_lit("Arrastrá en el mapa: el borde y el centro de la rotonda, el radio de cada esquina."));
                if (!p.corner_radii.empty() || !p.corner_kerbs.empty()) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton(i18n::tr_lit("Esquinas iguales"))) {
                        p.corner_radii.clear(), p.corner_kerbs.clear();
                        junc_generate(false, true);
                    }
                }
                if (p.ring_dx != 0.f || p.ring_dy != 0.f) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton(i18n::tr_lit("Rotonda al centro"))) {
                        p.ring_dx = p.ring_dy = 0.f;
                        junc_generate(false, true);
                    }
                }
                        }
                    });
                    ImGui::EndTabBar();
                }
            }
            ImGui::EndChild();
            ImGui::Separator();
            // ---- saving ----
            const int notes = static_cast<int>(r.warnings.size()) + (r.off_road_paths > 0 ? 1 : 0);
            if (notes > 0) {
                ImGui::TextColored(th::rgb(th::warning), i18n::tr_lit("%d avisos (pasá el mouse para verlos)"), notes);
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.f);
                    if (r.off_road_paths > 0)
                        ImGui::Text(i18n::tr_lit("%d uniones de carril pasan cerca de la vereda (probá otro radio)."), r.off_road_paths);
                    for (const auto& w : r.warnings) ImGui::TextUnformatted(w.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
            } else {
                message();
            }
            // (the links that do not fit, by road and lane: what to give more room)
            for (std::size_t k = 0; k < r.tight.size() && k < 3; ++k) {
                const auto& t = r.tight[k];
                auto lane_no = [&](int arm, int sli) { // (as the lanes window counts them: from the left of the .sli)
                    if (arm < 0 || static_cast<std::size_t>(arm) >= r.arms.size()) return 0;
                    int n = 0;
                    for (const auto& l : r.arms[static_cast<std::size_t>(arm)].lanes) {
                        n += l.typ == 0 ? 1 : 0;
                        if (l.sli == sli) return n;
                    }
                    return 0;
                };
                ImGui::PushStyleColor(ImGuiCol_Text, th::rgb(th::warning));
                if (t.from_arm >= 0 && t.to_arm >= 0)
                    ImGui::TextWrapped(i18n::tr_lit("No entra: calle %d (carril %d) a calle %d. Le faltan %.1f m hasta el cordón."), t.from_arm + 1,
                                       lane_no(t.from_arm, t.from_sli), t.to_arm + 1, t.lack);
                else
                    ImGui::TextWrapped(i18n::tr_lit("No entra: calle %d. Le faltan %.1f m hasta el cordón."), (std::max)(t.from_arm, t.to_arm) + 1, t.lack);
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) junc.main_hov_arm = t.from_arm >= 0 ? t.from_arm : t.to_arm; // (that road outlined)
            }
            if (!r.tight.empty()) note(i18n::tr_lit("El cruce necesita más lugar: alejá esas calles del centro o achicá el radio de la esquina."));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.62f);
            ImGui::InputText(i18n::tr_lit("Nombre"), junc.name, IM_ARRAYSIZE(junc.name));
            const bool editing = junc.edit_obj != 0;
            if (editing) {
                if (primary(i18n::tr_lit("Guardar cambios"), ImVec2(-FLT_MIN, 36.f))) junc_save_edit();
                tip(i18n::tr_lit("El cruce del mapa se reemplaza por este, en el mismo lugar (Ctrl+Z lo deshace). Se escribe un .sco nuevo al lado del "
                                 "suyo: otros cruces iguales no cambian."));
                if (ImGui::Button(i18n::tr_lit("Guardar en el mapa..."), ImVec2(-FLT_MIN, 0.f))) junc_save();
            } else if (primary(i18n::tr_lit("Guardar en el mapa..."), ImVec2(-FLT_MIN, 36.f))) {
                junc_save();
            }
            tip(i18n::tr_lit("Elegís la carpeta del .sco y el cruce queda puesto en el mapa."));
            if (editing) {
                if (ImGui::SmallButton(i18n::tr_lit("Descartar cambios"))) junc_set_active(false);
                tip(i18n::tr_lit("Cierra el creador y deja el cruce como estaba."));
            } else if (ImGui::SmallButton(i18n::tr_lit("Descartar y empezar de nuevo"))) {
                junc_set_active(false);
                junc_set_active(true);
                junc.added_ids.clear();
                junc.prm.lane_opts.clear();
                junc.prm.arm_opts.clear();
                junc.prm.lane_rules.clear();
            }
        }
        // the hovered .sco / .sli while picking (yellow)
        if (junc.tex_pick_kind != 0) {
            int pw = 1, ph = 1;
            glfwGetFramebufferSize(window, &pw, &ph);
            float fw = static_cast<float>((std::max)(1, pw)), fh = static_cast<float>((std::max)(1, ph));
            float wvp[16]{};
            camera.build_world_view_proj(fw / fh, wvp);
            float mx = 0.f, my = 0.f;
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            junc.tex_pick_hover = imgui_overlay.wants_capture_mouse() ? -1
                                  : junc.tex_pick_kind == 1   ? pick_object_index(mx, my, fw, fh, wvp)
                                                              : pick_spline_index(mx, my, fw, fh, wvp);
            const auto h = static_cast<std::size_t>(junc.tex_pick_hover);
            if (junc.tex_pick_hover >= 0) {
                if (junc.tex_pick_kind == 1 && h < edit_objects.size()) {
                    for (const auto& sp : scene_places)
                        if (sp.alive && sp.object_id == edit_objects[h].id) renderer.set_chunk_highlight(sp.chunk, 0.55f, 1.f, 0.9f, 0.15f);
                } else if (junc.tex_pick_kind >= 2 && h < edit_splines.size()) {
                    if (const auto* gs = find_spline_gpu(edit_splines[h].id))
                        for (const auto c : gs->chunks) renderer.set_chunk_highlight(c, 0.55f, 1.f, 0.9f, 0.15f);
                }
            }
        }
        if ((marks_changed || tex_changed || rules_changed) && junc.have) junc_generate(false, true);
        // (the shape's sliders: live while dragged, at most every 0.3 s, and once more when let go)
        if (junc.live_dirty && junc.have && (ImGui::GetTime() - junc.live_last > 0.3 || !ImGui::IsAnyItemActive())) {
            junc.live_dirty = false;
            junc.live_last = ImGui::GetTime();
            junc_generate(false, true);
        } else if (!junc.have) {
            junc.live_dirty = false;
        }
        junc_draw_streets(junc.have ? junc.spline_ids : picked);
        junc_draw_view();
        junc_draw_lanes_window();
        junc_draw_pick_window();
    };
