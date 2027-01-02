    // ---------------------------------------------------------------------------------------------------------------
    // Herramientas > Objetos en fila al costado: a .sco every so many metres along the streets picked, on one or both
    // sides, with a random offset and a chance to skip. The places show on the map while the options change; "Colocar"
    // puts them all (one undo step; a few ms per frame) and leaves them selected as a group.
    // ---------------------------------------------------------------------------------------------------------------
    struct RowObjectsState {
        bool open = false;
        std::filesystem::path sco;
        int side = 1; // 0 left, 1 right, 2 both, 3 one side and then the other
        float dist = 1.f, spacing = 20.f, first = 0.f, yaw = 0.f, jitter = 0.f;
        int skip = 0;
        bool on_road = false; // stands at the street's height instead of the ground's
        unsigned seed = 1;
        struct At {
            float x = 0.f, y = 0.f, z = 0.f, yaw = 0.f;
        };
        std::vector<At> at;
        std::size_t sig = 0;
        std::size_t next = 0; // while placing
        bool placing = false;
        std::vector<std::int32_t> ids;
    } row_obj;
    auto row_splines = [&]() {
        std::vector<int> v;
        for (const int i : group_sel_spl)
            if (i >= 0 && static_cast<std::size_t>(i) < edit_splines.size() && std::find(v.begin(), v.end(), i) == v.end()) v.push_back(i);
        if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size() &&
            std::find(v.begin(), v.end(), selected_spline) == v.end())
            v.push_back(selected_spline);
        return v;
    };
    auto row_compute = [&](const std::vector<int>& which) {
        auto& st = row_obj;
        st.at.clear();
        std::mt19937 rng(st.seed);
        std::uniform_real_distribution<float> unit(0.f, 1.f);
        const float step = (std::max)(0.5f, st.spacing);
        // streets that follow on from each other are one row: the spacing runs on over the joints
        std::vector<int> left = which;
        float carry = st.first, tx = 0.f, ty = 0.f;
        bool chained = false;
        int turn = 0;
        while (!left.empty() && st.at.size() < 5000) {
            const auto end = [&](int i, bool e) { return spline::evaluate_spline(edit_splines[static_cast<std::size_t>(i)], e ? edit_splines[static_cast<std::size_t>(i)].length : 0.f); };
            std::size_t pick = 0;
            bool rev = false, joined = false;
            if (chained)
                for (std::size_t k = 0; k < left.size() && !joined; ++k)
                    for (const bool e : {false, true}) {
                        const auto p = end(left[k], e);
                        if (std::hypot(p.x - tx, p.y - ty) > 0.5f) continue;
                        pick = k, rev = e, joined = true;
                        break;
                    }
            if (!joined) {
                carry = st.first;
                turn = 0;
                for (std::size_t k = 0; k < left.size(); ++k) { // (one no other runs into: a row's beginning)
                    const auto p = end(left[k], false);
                    if (std::none_of(left.begin(), left.end(), [&](int o) {
                            const auto q = end(o, true);
                            return o != left[k] && std::hypot(p.x - q.x, p.y - q.y) < 0.5f;
                        })) {
                        pick = k;
                        break;
                    }
                }
            }
            const auto& s = edit_splines[static_cast<std::size_t>(left[pick])];
            const auto tip = end(left[pick], !rev);
            tx = tip.x, ty = tip.y;
            chained = true;
            left.erase(left.begin() + static_cast<std::ptrdiff_t>(pick));
            const auto def = spline::load_sli_shared(s.sli_path);
            if (!def || s.length < 0.1f) continue;
            float lo = 1e9f, hi = -1e9f, zlo = 0.f, zhi = 0.f;
            for (const auto& pr : def->profiles)
                for (const auto& pp : pr) {
                    if (pp.x < lo) lo = pp.x, zlo = pp.z;
                    if (pp.x > hi) hi = pp.x, zhi = pp.z;
                }
            if (lo > hi)
                for (const auto& pa : def->paths) {
                    lo = (std::min)(lo, pa.lateral - 0.5f * pa.width);
                    hi = (std::max)(hi, pa.lateral + 0.5f * pa.width);
                    zlo = zhi = pa.height;
                }
            if (lo > hi) continue;
            float a = carry;
            for (; a <= s.length && st.at.size() < 5000; a += step, ++turn)
                for (const int sd : {-1, 1}) { // (left, right of the way the row runs)
                    if (st.side == 0 && sd > 0) continue;
                    if (st.side == 1 && sd < 0) continue;
                    if (st.side == 3 && (turn % 2 == 0) != (sd > 0)) continue;
                    const float skip = unit(rng) * 100.f, j1 = unit(rng) * 2.f - 1.f, j2 = unit(rng) * 2.f - 1.f;
                    if (skip < static_cast<float>(st.skip)) continue;
                    const float al = (std::clamp)((rev ? s.length - a : a) + j1 * st.jitter, 0.f, s.length);
                    const bool to_right = (sd > 0) != rev;           // right of the spline
                    const bool raw_hi = to_right != static_cast<bool>(s.mirror); // its .sli's own right
                    const float lat = raw_hi ? hi + st.dist + 0.5f * j2 * st.jitter : lo - st.dist - 0.5f * j2 * st.jitter;
                    const auto e = spline::evaluate_spline(s, al, lat, raw_hi ? zhi : zlo);
                    RowObjectsState::At p;
                    p.x = e.x, p.y = e.y, p.z = e.z;
                    if (!st.on_road)
                        if (const auto zh = sample_terrain_editor_xy_opt(e.x, e.y)) p.z = *zh;
                    // (0: its front along the street on the right side; mirrored on the left, so both look at the road alike)
                    p.yaw = std::fmod(e.heading_rad * 57.2957795f + (to_right ? 0.f : 180.f) + st.yaw + 720.f, 360.f);
                    st.at.push_back(p);
                }
            carry = a - s.length;
        }
    };
    auto row_place = [&]() {
        if (row_obj.at.empty() || row_obj.sco.empty() || row_obj.placing) return;
        push_undo("row_objects");
        row_obj.placing = true;
        row_obj.next = 0;
        row_obj.ids.clear();
    };
    // every frame: places what is waiting, a few ms at a time
    auto row_tick = [&]() {
        auto& st = row_obj;
        if (!st.placing) return;
        const auto t0 = std::chrono::steady_clock::now();
        while (st.next < st.at.size() && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() < 5.0) {
            const auto& p = st.at[st.next++];
            map::MapObjectInst o{};
            o.id = next_object_id();
            o.sco_path = st.sco;
            o.position.x = p.x;
            o.position.y = p.y;
            const auto* sc = sco::load_sco(st.sco);
            o.position.z = p.z - terrain_add(sc && sco::skip_terrain_add(*sc), p.x, p.y); // (p.z is the world's: most objects count theirs from the ground)
            o.rotation_deg.x = p.yaw;
            fill_sco_map_extras(o);
            edit_objects.push_back(o);
            transient_objects.push_back(o);
            spawn_editor_object_gpu(edit_objects.back());
            sync_object_gpu(edit_objects.back());
            persist_editor_xy(p.x, p.y);
            st.ids.push_back(o.id);
        }
        if (st.next < st.at.size()) return;
        st.placing = false;
        const std::unordered_set<std::int32_t> mine(st.ids.begin(), st.ids.end());
        group_sel_obj.clear();
        group_sel_obj_ids.clear();
        group_sel_spl.clear();
        group_sel_spl_ids.clear();
        for (std::size_t i = 0; i < edit_objects.size(); ++i)
            if (mine.count(edit_objects[i].id)) {
                group_sel_obj.push_back(static_cast<int>(i));
                group_sel_obj_ids.push_back(edit_objects[i].id);
            }
        selected_object = group_sel_obj.empty() ? -1 : group_sel_obj.back();
        selected_spline = -1;
        refresh_editor_lists();
        st.at.clear();
        st.sig = 0;
        panel.set_status(std::to_string(st.ids.size()) + omsi::ui::i18n::tr_lit(" objetos puestos en fila (seleccionados: G mover, Supr borrar, Ctrl+Z deshacer)"));
        log::info("row objects placed " + std::to_string(st.ids.size()) + " " + omsi::path_utf8(st.sco));
    };
    auto row_draw = [&]() {
        namespace i18n = omsi::ui::i18n;
        namespace th = omsi::ui::theme;
        row_tick();
        auto& st = row_obj;
        if (!st.open) return;
        ImGui::SetNextWindowSize(ImVec2(360.f, 0.f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin((std::string(i18n::tr_lit("Objetos en fila al costado")) + "###row_objects").c_str(), &st.open, ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        // which object
        if (st.sco.empty()) {
            const auto c = panel.catalog_selected_path();
            if (c.extension() == ".sco") st.sco = c;
        }
        ImGui::TextColored(th::rgb(st.sco.empty() ? th::warning : th::accent), "%s",
                           st.sco.empty() ? i18n::tr_lit("Elegí un objeto (.sco)") : omsi::path_utf8(st.sco.filename()).c_str());
        if (!st.sco.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", omsi::path_utf8(st.sco).c_str());
        if (ImGui::SmallButton(i18n::tr_lit("El del catálogo"))) {
            const auto c = panel.catalog_selected_path();
            if (c.extension() == ".sco") st.sco = c;
            else panel.set_status(i18n::tr_lit("En el catálogo no hay un .sco elegido"));
        }
        ImGui::SameLine();
        const bool has_obj = selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size();
        ImGui::BeginDisabled(!has_obj);
        if (ImGui::SmallButton(i18n::tr_lit("El elegido en el mapa"))) st.sco = edit_objects[static_cast<std::size_t>(selected_object)].sco_path;
        ImGui::EndDisabled();
        ImGui::Separator();
        const auto which = row_splines();
        if (which.empty()) ImGui::TextWrapped("%s", i18n::tr_lit("Elegí una o más calles (Ctrl+clic). Las que siguen una a otra cuentan como una sola fila."));
        const char* sides[] = {i18n::tr_lit("Izquierda"), i18n::tr_lit("Derecha"), i18n::tr_lit("Los dos lados"), i18n::tr_lit("Alternados")};
        ImGui::PushItemWidth(170.f);
        ImGui::Combo(i18n::tr_lit("Lado"), &st.side, sides, 4);
        if (ImGui::DragFloat(i18n::tr_lit("Distancia al borde"), &st.dist, 0.05f, -20.f, 50.f, "%.2f m") && st.dist < 0.f) st.on_road = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Desde el borde de afuera de la calle con su vereda. Negativa: sobre la vereda o la calle."));
        ImGui::DragFloat(i18n::tr_lit("Separación"), &st.spacing, 0.1f, 0.5f, 500.f, "%.1f m");
        ImGui::DragFloat(i18n::tr_lit("El primero a"), &st.first, 0.1f, 0.f, 500.f, "%.1f m");
        ImGui::DragFloat(i18n::tr_lit("Giro sobre la calle"), &st.yaw, 1.f, -180.f, 180.f, "%.0f°");
        ImGui::DragFloat(i18n::tr_lit("Corrimiento al azar"), &st.jitter, 0.05f, 0.f, 20.f, "%.2f m");
        ImGui::SliderInt(i18n::tr_lit("Saltear"), &st.skip, 0, 95, "%d %%");
        ImGui::PopItemWidth();
        ImGui::Checkbox(i18n::tr_lit("A la altura de la calle (no del terreno)"), &st.on_road);
        if (st.jitter > 0.f || st.skip > 0)
            if (ImGui::SmallButton(i18n::tr_lit("Otro azar"))) ++st.seed;
        // the places: again only when something changed
        std::size_t sig = 1469598103u;
        auto mix = [&](float v) { sig = sig * 1099511628211ull + std::hash<float>{}(v); };
        for (const float v : {static_cast<float>(st.side), st.dist, st.spacing, st.first, st.yaw, st.jitter, static_cast<float>(st.skip), st.on_road ? 1.f : 0.f, static_cast<float>(st.seed)}) mix(v);
        for (const int i : which) {
            const auto& s = edit_splines[static_cast<std::size_t>(i)];
            for (const float v : {static_cast<float>(s.id), s.position.x, s.position.y, s.position.z, s.heading_deg, s.length, s.radius}) mix(v);
        }
        if (!st.placing && sig != st.sig) {
            st.sig = sig;
            row_compute(which);
        }
        ImGui::Text(i18n::tr_lit("%d objetos"), static_cast<int>(st.at.size()));
        ImGui::BeginDisabled(st.sco.empty() || st.at.empty() || st.placing || view_only);
        if (ImGui::Button(i18n::tr_lit("Colocar"), ImVec2(-FLT_MIN, 32.f))) row_place();
        ImGui::EndDisabled();
        ImGui::End();
        // where they go
        if (ImDrawList* dl = ImGui::GetBackgroundDrawList(); dl && !st.placing) {
            float fw = 1.f, fh = 1.f, sx = 1.f, sy = 1.f, wvp[16]{};
            junc_screen(fw, fh, wvp, sx, sy);
            for (const auto& p : st.at) {
                float a = 0.f, b = 0.f, c = 0.f, d = 0.f;
                if (!world_to_screen(p.x, p.y, p.z + 0.1f, 0.f, 0.f, fw, fh, wvp, a, b)) continue;
                const ImVec2 q(a * sx, b * sy);
                const float h = p.yaw * 0.0174532925f;
                if (world_to_screen(p.x + std::sin(h) * 1.5f, p.y + std::cos(h) * 1.5f, p.z + 0.1f, 0.f, 0.f, fw, fh, wvp, c, d))
                    dl->AddLine(q, ImVec2(c * sx, d * sy), IM_COL32(230, 185, 110, 255), 2.f);
                dl->AddCircleFilled(q, 4.f, IM_COL32(230, 185, 110, 230));
                dl->AddCircle(q, 4.f, IM_COL32(20, 17, 15, 255));
            }
        }
    };
