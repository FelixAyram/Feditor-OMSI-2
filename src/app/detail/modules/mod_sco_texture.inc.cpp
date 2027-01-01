    // ---- "Texturas del objeto": the pictures of the chosen .sco changed, or several brought to one texture
    // (ui/sco_texture_window.hpp; the work is in sco_texture_tools.hpp, on copies) ----
    // On the map each object gives way to its copy: those chosen or every one of that .sco. One step to undo.
    auto sco_texture_swap = [&](const std::vector<std::pair<std::filesystem::path, std::filesystem::path>>& to, bool every) -> int {
        if (view_only) {
            panel.set_status(omsi::ui::i18n::tr_lit("Sólo lectura: la copia quedó guardada, pero no se cambió el mapa."));
            return 0;
        }
        std::unordered_set<int> chosen(group_sel_obj.begin(), group_sel_obj.end());
        if (selected_object >= 0) chosen.insert(selected_object);
        int n = 0;
        for (std::size_t i = 0; i < edit_objects.size(); ++i) {
            if (!every && !chosen.count(static_cast<int>(i))) continue;
            auto& o = edit_objects[i];
            const auto it = std::find_if(to.begin(), to.end(), [&](const auto& p) { return p.first == o.sco_path; });
            if (it == to.end()) continue;
            if (n++ == 0) push_undo("sco_texture");
            o.sco_path = it->second;
            fill_sco_map_extras(o);
            spawn_editor_object_gpu(o);
            upsert_transient_object(o);
            persist_editor_xy(o.position.x, o.position.y);
            if (map::MapTileData* tile = find_tile_mut_xy(o.position.x, o.position.y)) {
                sync_tile_lists_only(*tile);
                mark_tile_dirty(tile->grid_x, tile->grid_y);
            }
        }
        if (n) {
            edit_obj_index_size = static_cast<std::size_t>(-1);
            xform_soa.rebuild_from(edit_objects);
            path_rails_detect_now = true;
            refresh_editor_lists(); // (the lists and the title name the copy)
        }
        return n;
    };
    struct ScoTextureEnd { // (leaving the editor)
        ~ScoTextureEnd() { ui::stop_sco_texture_window(); }
    };
    ScoTextureEnd sco_texture_end;
    auto draw_sco_texture = [&]() {
        auto& st = panel.imgui_state();
        static bool s_busy = false; // (closed with work under way, or with changes not saved)
        if (!st.sco_texture_open && !s_busy) return;
        ui::ScoTextureWindowIn w;
        w.open = &st.sco_texture_open;
        w.tab = &st.sco_texture_tab;
        if (st.sco_texture_open) {
            std::filesystem::path first;
            if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()) first = edit_objects[static_cast<std::size_t>(selected_object)].sco_path;
            w.chosen = st.sel_sco_kinds;
            std::stable_partition(w.chosen.begin(), w.chosen.end(), [&](const auto& c) { return c.first == first; });
        }
        static const HWND s_owner = FindWindowW(L"GLFW30", nullptr);
        w.owner = s_owner;
        w.omsi_root = cfg.omsi_root.empty() ? cfg.global.root : cfg.omsi_root;
        w.swap = sco_texture_swap;
        w.status = [&](const std::string& m) { panel.set_status(m); };
        s_busy = ui::draw_sco_texture_window(w);
    };
