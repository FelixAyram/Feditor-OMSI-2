    // ---------------------------------------------------------------------------------------------------------------
    // Herramientas > Crear cruce / rotonda: 2+ road splines (with paths) that end round a gap become one .sco +
    // .o3d that closes it - road plate, rounded kerbs, sidewalk corners, island - with the lanes joined by
    // [path]s (editor::build_junction). Generate shows it on the map (a preview object), Regenerate makes
    // another, Save asks for the folder and keeps it on the map.
    // ---------------------------------------------------------------------------------------------------------------
    struct JunctionToolState {
        bool active = false;
        editor::JunctionParams prm{};
        std::vector<std::int32_t> spline_ids; // the arms of the last Generate
        std::vector<std::int32_t> added_ids;  // picked one by one ("Agregar la seleccionada", e.g. from the list)
        std::int32_t preview_obj = 0;
        std::filesystem::path preview_dir;
        editor::JunctionResult last{};
        bool have = false;
        char name[64] = "f4_cruce";
        std::filesystem::path last_dir;
        std::string msg;
        bool msg_err = false;
        int gen_counter = 0;
        // texture Pick from a .sco / .sli of the map (like Make mesh): slot 0 road, 1 sidewalk, 2 kerb, 3 island
        int tex_pick_kind = 0; // 0 off, 1 .sco, 2 .sli
        int tex_pick_slot = 0;
        int tex_pick_hover = -1;
        bool tex_list_open = false;
        int tex_list_slot = 0;
        std::string tex_src;
        std::vector<std::filesystem::path> tex_list;
    };
    JunctionToolState junc;
    // Undo / Redo of the tool: every Generate / Regenerate is a step (its options, its arms and the result shown);
    // going back puts that preview on the map again with the options it had
    struct JunctionSnap {
        editor::JunctionParams prm{};
        std::vector<std::int32_t> spline_ids;
        editor::JunctionResult last{};
        bool have = false;
    };
    std::vector<JunctionSnap> junc_hist;
    int junc_hist_pos = -1;
    {
        // previews of earlier sessions that were never saved (their folders could not go while mapped)
        const auto prev_root = (cfg.omsi_root.empty() ? cfg.global.root : cfg.omsi_root) / "Sceneryobjects" / "f4_bake" /
                               "_junction_preview";
        std::error_code ec;
        if (std::filesystem::is_directory(prev_root, ec)) {
            const auto now = std::filesystem::file_time_type::clock::now();
            for (const auto& de : std::filesystem::directory_iterator(prev_root, ec)) {
                const auto t = std::filesystem::last_write_time(de.path(), ec);
                if (!ec && now - t > std::chrono::hours(6)) std::filesystem::remove_all(de.path(), ec);
            }
        }
    }

    auto junc_sli_has_paths = [](const std::filesystem::path& p) {
        const auto def = spline::load_sli_shared(p);
        return def && !def->paths.empty();
    };
    // the splines picked now: the group selection (Ctrl+click) plus the selected one
    auto junc_picked_ids = [&]() {
        std::vector<std::int32_t> ids;
        auto add = [&](int idx) {
            if (idx < 0 || static_cast<std::size_t>(idx) >= edit_splines.size()) return;
            const auto& s = edit_splines[static_cast<std::size_t>(idx)];
            if (std::find(ids.begin(), ids.end(), s.id) != ids.end()) return;
            if (!junc_sli_has_paths(s.sli_path)) return;
            ids.push_back(s.id);
        };
        for (int gi : group_sel_spl) add(gi);
        add(selected_spline);
        for (const auto id : junc.added_ids)
            for (std::size_t i = 0; i < edit_splines.size(); ++i)
                if (edit_splines[i].id == id) add(static_cast<int>(i));
        return ids;
    };
    auto junc_remove_preview = [&]() {
        if (junc.preview_obj != 0) {
            const std::int32_t oid = junc.preview_obj;
            mark_editor_object_deleted(oid);
            purge_path_rails_for_owner(oid, true);
            for (auto& sp : scene_places)
                if (sp.object_id == oid) {
                    sp.alive = false;
                    renderer.set_chunk_visible(sp.chunk, false);
                }
            for (auto& mk : end_markers)
                if (mk.from_object && mk.owner_id == oid) {
                    mk.alive = false;
                    renderer.set_chunk_visible(mk.chunk, false);
                }
            for (std::size_t i = 0; i < edit_objects.size(); ++i)
                if (edit_objects[i].id == oid) {
                    if (selected_object == static_cast<int>(i)) selected_object = -1;
                    else if (selected_object > static_cast<int>(i)) --selected_object;
                    edit_objects.erase(edit_objects.begin() + static_cast<std::ptrdiff_t>(i));
                    break;
                }
            transient_objects.erase(std::remove_if(transient_objects.begin(), transient_objects.end(),
                                                   [&](const map::MapObjectInst& o) { return o.id == oid; }),
                                    transient_objects.end());
            junc.preview_obj = 0;
            refresh_editor_lists();
        }
        if (!junc.preview_dir.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(junc.preview_dir, ec); // (a mapped file may stay until the next start)
            junc.preview_dir.clear();
        }
    };
    auto junc_spawn = [&](const std::filesystem::path& sco_path, float x, float y, float z, bool saved) -> std::int32_t {
        sco::invalidate_sco_cache(sco_path);
        map::MapObjectInst o{};
        o.id = next_object_id();
        o.sco_path = sco_path;
        o.position.x = x;
        o.position.y = y;
        o.position.z = z;
        edit_objects.push_back(o);
        transient_objects.push_back(o);
        spawn_editor_object_gpu(edit_objects.back());
        if (saved) persist_editor_xy(x, y); // (a preview is not an edit: no tile write, no "keep *_actual?" on exit)
        refresh_editor_lists();
        return o.id;
    };
    // the AI drives a junction the moment it is on the map: the removed preview's lanes retired, the new ones sent
    // now (left to the traffic's own ring of feeds, they came up to two seconds later), the bus autopilot's
    // network built again
    auto junc_ai_now = [&](float x, float y) {
        ai_net.cx = 1e9f;
        if (!ai_traffic) return;
        ai_traffic_live_refresh();
        ai_traffic_feed(x, y);
    };
    // the preview object of a result: written to a fresh folder (the last one may still be mapped) and spawned
    auto junc_put_preview = [&](const editor::JunctionResult& res) -> bool {
        namespace i18n = omsi::ui::i18n;
        junc_remove_preview();
        const auto root = (cfg.omsi_root.empty() ? cfg.global.root : cfg.omsi_root) / "Sceneryobjects" / "f4_bake" /
                          "_junction_preview";
        ++junc.gen_counter;
        const auto dir = root / ("g" + std::to_string(junc.gen_counter) + "_" +
                                 std::to_string(static_cast<long long>(GetTickCount64() % 1000000)));
        std::string err;
        const auto sco_path = editor::write_junction_sco(res, dir, "preview", cfg.omsi_root, err);
        if (sco_path.empty()) {
            junc.msg = i18n::tr_lit("No se pudo escribir la vista previa: ") + err;
            junc.msg_err = true;
            return false;
        }
        junc.preview_dir = dir;
        junc.preview_obj = junc_spawn(sco_path, res.cx, res.cy, res.cz, false);
        junc_ai_now(res.cx, res.cy);
        return true;
    };
    // update: the same arms, size and view again with changed options (the lane turn toggles)
    auto junc_generate = [&](bool regen, bool update = false) {
        namespace i18n = omsi::ui::i18n;
        auto ids = junc_picked_ids();
        if (update && junc.spline_ids.size() >= 2) ids = junc.spline_ids;
        if (ids.size() < 2 && regen) ids = junc.spline_ids; // Regenerate keeps the arms it had
        if (ids.size() < 2) {
            junc.msg = i18n::tr_lit("Elegí al menos 2 calles con paths (Ctrl+clic en cada una).");
            junc.msg_err = true;
            return;
        }
        std::vector<map::SplineInst> pack;
        for (const auto id : ids)
            for (const auto& s : edit_splines)
                if (s.id == id) {
                    pack.push_back(s);
                    break;
                }
        if (update) {
        } else if (regen) {
            ++junc.prm.variant;
        } else {
            junc.prm.variant = 0;
        }
        auto res = editor::build_junction(pack, cfg.omsi_root, junc.prm);
        if (!res.error.empty()) {
            junc.msg = res.error;
            junc.msg_err = true;
            return;
        }
        if (junc_hist.empty()) junc_hist.push_back({junc.prm, junc.spline_ids, junc.last, junc.have}); // (the start)
        if (!junc_put_preview(res)) return;
        if (!regen && !update) {
            // the preview has to be seen: aim the camera at the junction (Regenerate leaves the view alone)
            camera_apply_silent = true;
            camera.target_x = res.cx;
            camera.target_y = res.cy;
            camera.target_z = res.cz;
            camera.ground_z = res.cz;
            camera.radius = std::max(camera.radius, 55.f);
            camera.reset_mouse();
            camera_track_last = {res.cx, res.cy, res.cz, camera.radius};
            camera_track_init = true;
            camera_apply_silent = false;
        }
        junc.spline_ids = ids;
        junc.last = std::move(res);
        junc.have = true;
        if (junc_hist_pos + 1 < static_cast<int>(junc_hist.size()))
            junc_hist.erase(junc_hist.begin() + (junc_hist_pos + 1), junc_hist.end());
        junc_hist.push_back({junc.prm, junc.spline_ids, junc.last, true});
        constexpr std::size_t kMaxHist = 40;
        if (junc_hist.size() > kMaxHist) junc_hist.erase(junc_hist.begin(), junc_hist.end() - kMaxHist);
        junc_hist_pos = static_cast<int>(junc_hist.size()) - 1;
        char buf[256];
        std::snprintf(buf, sizeof(buf), i18n::tr_lit("%s: %d calles, %d uniones de carril, %d esquinas peatonales"),
                      junc.prm.kind == 1 ? i18n::tr_lit("Rotonda") : i18n::tr_lit("Cruce"),
                      static_cast<int>(junc.last.arms.size()), junc.last.car_links, junc.last.ped_links);
        junc.msg = buf;
        junc.msg_err = false;
        panel.set_status(junc.msg);
    };
    auto junc_save_to = [&](const std::filesystem::path& picked_dir) {
        namespace i18n = omsi::ui::i18n;
        if (!junc.have) return;
        const std::filesystem::path* picked = &picked_dir;
        std::string stem = junc.name;
        while (!stem.empty() && (stem.back() == ' ' || stem.back() == '\t')) stem.pop_back();
        if (stem.empty()) stem = "f4_cruce";
        for (char& c : stem)
            if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                c = '_';
        HWND owner = glfwGetWin32Window(window);
        junc.last_dir = *picked;
        std::error_code ec;
        if (std::filesystem::exists(*picked / (stem + ".sco"), ec) ||
            std::filesystem::exists(*picked / "model" / (stem + ".o3d"), ec)) {
            if (MessageBoxW(owner, i18n::tr_litw(L"El .sco/.o3d ya existe. ¿Sobrescribir?"), L"Cruce",
                            MB_YESNO | MB_ICONWARNING) != IDYES)
                return;
        }
        std::string err;
        const auto sco_path = editor::write_junction_sco(junc.last, *picked, stem, cfg.omsi_root, err);
        if (sco_path.empty()) {
            junc.msg = i18n::tr_lit("No se pudo guardar: ") + err;
            junc.msg_err = true;
            return;
        }
        const float x = junc.last.cx, y = junc.last.cy, z = junc.last.cz;
        junc_remove_preview();
        push_undo("junction_save");
        junc_spawn(sco_path, x, y, z, true);
        junc_ai_now(x, y);
        panel.remember_catalog_path(sco_path);
        junc.have = false;
        junc_hist.clear();
        junc_hist_pos = -1;
        junc.msg = i18n::tr_lit("Guardado: ") + omsi::path_utf8(sco_path);
        junc.msg_err = false;
        panel.set_status(junc.msg);
        log::info("junction saved " + omsi::path_utf8(sco_path));
    };
    auto junc_step = [&](int dir) {
        namespace i18n = omsi::ui::i18n;
        if (junc_hist.empty() || junc_hist_pos < 0) {
            panel.set_status(i18n::tr_lit("Cruce: nada que deshacer / rehacer"));
            return;
        }
        const int to = junc_hist_pos + dir;
        if (to < 0 || to >= static_cast<int>(junc_hist.size())) {
            panel.set_status(i18n::tr_lit("Cruce: nada que deshacer / rehacer"));
            return;
        }
        const JunctionSnap s = junc_hist[static_cast<std::size_t>(to)];
        junc.prm = s.prm;
        junc.spline_ids = s.spline_ids;
        if (s.have) {
            if (!junc_put_preview(s.last)) return;
            junc.last = s.last;
            junc.have = true;
        } else {
            junc_remove_preview();
            junc.have = false;
            junc_ai_now(junc.last.cx, junc.last.cy);
        }
        junc_hist_pos = to;
        junc.msg = dir < 0 ? i18n::tr_lit("Cruce: deshecho") : i18n::tr_lit("Cruce: rehecho");
        junc.msg_err = false;
        panel.set_status(junc.msg);
    };
    auto junc_undo = [&]() { junc_step(-1); };
    auto junc_redo = [&]() { junc_step(+1); };
    auto junc_save = [&]() {
        if (!junc.have) return;
        std::filesystem::path start = junc.last_dir;
        if (start.empty()) start = cfg.omsi_root / "Sceneryobjects";
        folder_picker.request(omsi::ui::i18n::tr_lit("Guardar el cruce (.sco + .o3d) en..."), start, save_places(),
                              [&](const std::filesystem::path& dir) { junc_save_to(dir); });
    };
    auto junc_tex_field = [&](int slot) -> std::filesystem::path& {
        auto& p = junc.prm;
        return slot == 0 ? p.tex_road : slot == 1 ? p.tex_side : slot == 2 ? p.tex_kerb : p.tex_island;
    };
    // the textures of the .sco / .sli under the click (same list as Make mesh's Pick)
    auto junc_tex_pick_click = [&](float mx, float my, float fw, float fh, const float* wvp) {
        namespace i18n = omsi::ui::i18n;
        const bool obj = junc.tex_pick_kind == 1;
        const int idx = obj ? pick_object_index(mx, my, fw, fh, wvp) : pick_spline_index(mx, my, fw, fh, wvp);
        if (idx < 0 || (obj && static_cast<std::size_t>(idx) >= edit_objects.size()) ||
            (!obj && static_cast<std::size_t>(idx) >= edit_splines.size())) {
            panel.set_status(obj ? i18n::tr_lit("Pick textura: click sobre un .sco") : i18n::tr_lit("Pick textura: click sobre un .sli"));
            return;
        }
        std::vector<std::filesystem::path> out;
        std::unordered_set<std::string> seen;
        auto add = [&](const std::filesystem::path& from, const std::string& name) {
            if (name.empty()) return;
            const auto r = gfx::dx12::resolve_texture_path(from, name, cfg.omsi_root);
            if (!r) return;
            if (seen.insert(r->lexically_normal().string()).second) out.push_back(*r);
        };
        if (obj) {
            const auto& o = edit_objects[static_cast<std::size_t>(idx)];
            junc.tex_src = o.sco_path.filename().string();
            if (const auto* sco = sco::load_sco(o.sco_path)) {
                if (sco->tree.valid) add(o.sco_path, sco->tree.texture);
                for (const auto& ref : sco->meshes) {
                    if (ref.is_o3d) {
                        if (const auto m = o3d::load_mapped_shared(ref.mesh_file); m && m->valid())
                            for (const auto& mat : m->mesh().parse_materials()) add(ref.mesh_file, mat.texture);
                    } else if (const auto xf = xfile::load_x_file(ref.mesh_file)) {
                        for (const auto& part : xf->parts) add(ref.mesh_file, part.texture_filename);
                    }
                }
            }
        } else {
            const auto& s = edit_splines[static_cast<std::size_t>(idx)];
            junc.tex_src = s.sli_path.filename().string();
            if (const auto def = spline::load_sli(s.sli_path))
                for (const auto& t : def->textures) add(s.sli_path, t);
        }
        junc.tex_list = std::move(out);
        junc.tex_list_slot = junc.tex_pick_slot;
        junc.tex_list_open = true;
        junc.tex_pick_kind = 0;
        junc.tex_pick_hover = -1;
        panel.set_status(i18n::tr_lit("Texturas de ") + junc.tex_src + ": " + std::to_string(junc.tex_list.size()));
    };
    auto junc_set_active = [&](bool on) {
        if (on == junc.active) return;
        junc.active = on;
        junc.tex_pick_kind = 0;
        junc.tex_list_open = false;
        if (!on) {
            junc_remove_preview(); // (not saved: the preview goes)
            junc.have = false;
            junc_hist.clear();
            junc_hist_pos = -1;
        } else {
            junc.msg.clear();
        }
    };
    auto junc_draw_tab = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& p = junc.prm;
        const auto picked = junc_picked_ids();
        ImGui::TextWrapped("%s", i18n::tr_lit("Elegí con Ctrl+clic (herramienta Spline) 2 o más calles con paths que terminen alrededor de un hueco "
                                              "(2, 3, 4, 5, 6...). El cruce cierra el hueco."));
        ImGui::Spacing();
        const bool enough = picked.size() >= 2;
        ImGui::TextColored(enough ? ImVec4(0.45f, 0.85f, 0.5f, 1.f) : ImVec4(0.95f, 0.7f, 0.3f, 1.f),
                           i18n::tr_lit("Calles seleccionadas con paths: %d"), static_cast<int>(picked.size()));
        // one by one too: select a road (3D or the Spline tool's instance list) and add it
        {
            const bool can_add = selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size();
            ImGui::BeginDisabled(!can_add);
            if (ImGui::SmallButton(i18n::tr_lit("+ Agregar la seleccionada")) && can_add) {
                const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                if (std::find(junc.added_ids.begin(), junc.added_ids.end(), s.id) == junc.added_ids.end())
                    junc.added_ids.push_back(s.id);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(junc.added_ids.empty());
            if (ImGui::SmallButton(i18n::tr_lit("Vaciar lista"))) junc.added_ids.clear();
            ImGui::EndDisabled();
            if (!picked.empty()) {
                std::string ids_txt;
                for (const auto id : picked) ids_txt += (ids_txt.empty() ? "" : ", ") + std::to_string(id);
                ImGui::TextDisabled("%s", ids_txt.c_str());
            }
        }
        ImGui::Separator();
        ImGui::TextUnformatted(i18n::tr_lit("Tipo"));
        ImGui::SameLine();
        ImGui::RadioButton(i18n::tr_lit("Cruce"), &p.kind, 0);
        ImGui::SameLine();
        ImGui::RadioButton(i18n::tr_lit("Rotonda"), &p.kind, 1);
        ImGui::Checkbox(i18n::tr_lit("Conectar peatones"), &p.pedestrians);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Paths peatonales por cada esquina de vereda (de una calle a la siguiente)."));
        ImGui::SameLine();
        ImGui::Checkbox(i18n::tr_lit("Veredas y cordón"), &p.sidewalks);
        ImGui::Checkbox(i18n::tr_lit("Pasos peatonales (cebra)"), &p.crossings);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Una senda peatonal pintada en cada boca y paths para que los peatones crucen la calle ahí."));
        ImGui::SetNextItemWidth(160.f);
        if (p.kind == 0) {
            ImGui::SliderFloat(i18n::tr_lit("Radio de esquina (m)"), &p.corner_radius, 1.f, 30.f, "%.1f");
        } else {
            ImGui::SliderFloat(i18n::tr_lit("Radio rotonda (m)"), &p.ring_radius, 8.f, 45.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            ImGui::SliderFloat(i18n::tr_lit("Ancho del anillo (m)"), &p.ring_width, 4.f, 14.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            ImGui::SliderFloat(i18n::tr_lit("Abocinado (m)"), &p.flare, 1.f, 15.f, "%.1f");
            ImGui::SetNextItemWidth(160.f);
            ImGui::SliderInt(i18n::tr_lit("Carriles del anillo"), &p.ring_lanes, 1, 3);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", i18n::tr_lit("Cuántos carriles tiene el anillo. Al entrar, los carriles de la derecha van al "
                                                     "carril de afuera y los de la izquierda al de adentro; de cualquier carril se "
                                                     "puede salir en cualquier calle."));
        }
        ImGui::SetNextItemWidth(160.f);
        ImGui::SliderFloat(i18n::tr_lit("Escala de textura"), &p.texture_scale, 0.25f, 4.f, "%.2f");
        // textures of the parts: from the roads, or picked from a .sco / .sli of the map
        bool tex_changed = false;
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
                } else if (junc.tex_pick_kind == 2 && h < edit_splines.size()) {
                    if (const auto* gs = find_spline_gpu(edit_splines[h].id))
                        for (const auto c : gs->chunks) renderer.set_chunk_highlight(c, 0.55f, 1.f, 0.9f, 0.15f);
                }
            }
        }
        if (tex_changed && junc.have) junc_generate(false, true);
        if (junc.have && !junc.last.arms.empty()) {
            std::vector<std::string> names;
            for (std::size_t i = 0; i < junc.last.arms.size(); ++i)
                names.push_back(std::to_string(i + 1) + ". " + junc.last.arms[i].sli_name);
            p.texture_arm = (std::clamp)(p.texture_arm, 0, static_cast<int>(names.size()) - 1);
            ImGui::SetNextItemWidth(220.f);
            if (ImGui::BeginCombo(i18n::tr_lit("Textura de la calle"), names[static_cast<std::size_t>(p.texture_arm)].c_str())) {
                for (int i = 0; i < static_cast<int>(names.size()); ++i)
                    if (ImGui::Selectable(names[static_cast<std::size_t>(i)].c_str(), i == p.texture_arm)) p.texture_arm = i;
                ImGui::EndCombo();
            }
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(!enough);
        if (ImGui::Button(i18n::tr_lit("Generar"), ImVec2(110.f, 0.f))) junc_generate(false);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!junc.have);
        if (ImGui::Button(i18n::tr_lit("Regenerar"), ImVec2(110.f, 0.f))) junc_generate(true);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", i18n::tr_lit("Otro intento con las opciones de ahora (cambia el radio de las esquinas / la rotonda)."));
        ImGui::EndDisabled();
        {
            const bool can_undo = junc_hist_pos > 0;
            const bool can_redo = junc_hist_pos >= 0 && junc_hist_pos + 1 < static_cast<int>(junc_hist.size());
            ImGui::BeginDisabled(!can_undo);
            if (ImGui::Button(i18n::tr_lit("Deshacer"), ImVec2(110.f, 0.f))) junc_undo();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Ctrl+Z");
            ImGui::SameLine();
            ImGui::BeginDisabled(!can_redo);
            if (ImGui::Button(i18n::tr_lit("Rehacer"), ImVec2(110.f, 0.f))) junc_redo();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Ctrl+Shift+Z");
        }
        ImGui::SetNextItemWidth(160.f);
        ImGui::InputText(i18n::tr_lit("Nombre"), junc.name, IM_ARRAYSIZE(junc.name));
        ImGui::SameLine();
        ImGui::BeginDisabled(!junc.have);
        if (ImGui::Button(i18n::tr_lit("Guardar .sco..."))) junc_save();
        ImGui::EndDisabled();
        if (!junc.msg.empty()) {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, junc.msg_err ? ImVec4(1.f, 0.5f, 0.4f, 1.f) : ImVec4(0.6f, 0.9f, 0.6f, 1.f));
            ImGui::TextWrapped("%s", junc.msg.c_str());
            ImGui::PopStyleColor();
        }
        if (junc.have) {
            const auto& r = junc.last;
            ImGui::Separator();
            ImGui::TextDisabled("%s", r.right_hand ? i18n::tr_lit("Tránsito por la derecha (leído de las calles)")
                                                   : i18n::tr_lit("Tránsito por la izquierda (leído de las calles)"));
            // (from the result shown, not from the Type radio: switching type before Generate keeps the old one)
            if (r.crossings > 0) ImGui::TextDisabled(i18n::tr_lit("Pasos peatonales: %d"), r.crossings);
            if (r.ring_radius_used > 0.f)
                ImGui::TextDisabled(i18n::tr_lit("Radio de rotonda usado: %.1f m"), r.ring_radius_used);
            else if (r.corner_radius_used > 0.f)
                ImGui::TextDisabled(i18n::tr_lit("Radio de esquina usado: %.1f m"), r.corner_radius_used);
            if (ImGui::BeginTable("##junc_arms", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
                ImGui::TableSetupColumn(i18n::tr_lit("Calle"));
                ImGui::TableSetupColumn(i18n::tr_lit("Entran"));
                ImGui::TableSetupColumn(i18n::tr_lit("Salen"));
                ImGui::TableSetupColumn(i18n::tr_lit("Peat."));
                ImGui::TableSetupColumn(i18n::tr_lit("Ancho"));
                ImGui::TableHeadersRow();
                for (const auto& a : r.arms) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(a.sli_name.c_str());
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
            // which incoming lane may turn where (a crossing): toggles per lane, left to right as the driver sees them
            bool any_moves = false;
            for (const auto& a : r.arms) any_moves |= !a.moves.empty();
            bool rules_changed = false;
            if (any_moves && ImGui::TreeNodeEx(i18n::tr_lit("Giros por carril"), ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::TextDisabled("%s", i18n::tr_lit("Cada calle, sus carriles de izquierda a derecha (como los ve el conductor)."));
                const std::uint8_t bit_left = r.right_hand ? editor::kMoveAcross : editor::kMoveKerb;
                const std::uint8_t bit_right = r.right_hand ? editor::kMoveKerb : editor::kMoveAcross;
                for (std::size_t ai = 0; ai < r.arms.size(); ++ai) {
                    const auto& a = r.arms[ai];
                    if (a.moves.empty()) continue;
                    ImGui::PushID(static_cast<int>(ai));
                    ImGui::Text("%d. %s", static_cast<int>(ai + 1), a.sli_name.c_str());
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
                        if (vi) ImGui::SameLine(0.f, 14.f);
                        ImGui::BeginGroup();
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
                            if (ImGui::Checkbox(t.label, &on)) {
                                std::uint8_t nm = on ? static_cast<std::uint8_t>(m | t.bit) : static_cast<std::uint8_t>(m & ~t.bit);
                                if (nm == 0) nm = m; // a lane has to lead somewhere
                                if (rule_it == p.lane_rules.end()) {
                                    p.lane_rules.push_back({a.spline_id, a.moves});
                                    rule_it = p.lane_rules.end() - 1;
                                }
                                rule_it->moves = a.moves;
                                rule_it->moves[static_cast<std::size_t>(li)] = nm;
                                rules_changed = true;
                            }
                        }
                        ImGui::EndGroup();
                        ImGui::PopID();
                    }
                    ImGui::PopID();
                    if (rules_changed) break;
                }
                ImGui::TreePop();
            }
            if (r.off_road_paths > 0)
                ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.3f, 1.f),
                                   i18n::tr_lit("%d uniones de carril pasan cerca de la vereda (probá otro radio)."), r.off_road_paths);
            for (const auto& w : r.warnings) ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.3f, 1.f), "%s", w.c_str());
            ImGui::TextDisabled("%s", i18n::tr_lit("Nunca une un carril con otro que viene de frente ni con uno de su "
                                                   "misma calle: solo entrada -> salida de otra calle."));
            if (rules_changed) junc_generate(false, true);
        }
    };
