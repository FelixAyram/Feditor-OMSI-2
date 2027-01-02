    log::info("editor side panel open");
    // Declared early so path-rails / remesh pumps (this file + setup_03) can adapt to last frame ms.
    double g_stream_last_render_ms = 10.0;
    // Bumped once per editor frame: per-frame memo key for picks called from several places.
    std::uint64_t g_editor_frame_id = 0;
    double g_editor_frame_wall_ms = 16.0;

    std::function<void(std::int32_t)> path_rails_spline_commit_hook;
    input::LunaCamera camera{};
    camera.z_up = true;
    camera.mirror_x = true; // same as omsi-tt-viewer VIEW_MIRROR_X (OMSI Editor top-down)
    camera.editor_nav = true;
    camera.ground_z = 0.f;
    camera.sample_ground_xy = [&](float x, float y) -> std::optional<float> {
        return sample_terrain_editor_xy_opt(x, y);
    };
    auto update_renderer_tile_cull = [&]() {
        if (cfg.global.world_coordinates) {
            const float wx = tile_ox + camera.target_x;
            const float wy = tile_oy + camera.target_y;
            const auto& layout = world.tile_layout();
            const auto cell = map::grid_cell_at_world_xy(cfg.global, layout, wx, wy);
            if (cell.resolved) {
                const auto rect =
                    map::grid_tile_rect_at(cfg.global, layout, cell.grid_x, cell.grid_y);
                renderer.set_tile_cull_cell(rect.origin_x - tile_ox, rect.origin_y - tile_oy, rect.width_m,
                                            rect.height_m);
                return;
            }
        }
        renderer.set_tile_cull_cell(0.f, 0.f, tile_size_m, tile_size_m);
    };
    const float extent = terrain->size_meters;
    camera.frame_omsi_bounds(0.f, 0.f, 0.f, extent, extent, (std::max)(1.f, terrain->max_height));
    camera.radius = (std::max)(camera.radius, extent * 0.75f);
    // Camera on spawn focus (entry/stream) in editor-local coords (center tile at 0,0).
    {
        const auto& sp = world.spawn();
        camera.target_x = sp.position.x - tile_ox;
        camera.target_y = sp.position.y - tile_oy;
        camera.target_z = sp.position.z;
        if (spawn_on_ground) camera.target_z = editor::sample_terrain_height(*terrain, camera.target_x, camera.target_y);
        camera.radius = 40.f;
        if (cfg.restore_orbit) {
            camera.radius = cfg.restore_radius;
            camera.theta = cfg.restore_theta;
            camera.phi = cfg.restore_phi;
        }
    }
    auto visual_in_radius = [&](const float x, const float y) -> bool {
        if (editor_visual_radius_m <= 0.f) return true;
        const float dx = x - camera.target_x;
        const float dy = y - camera.target_y;
        return dx * dx + dy * dy <= editor_visual_radius_m * editor_visual_radius_m;
    };
    // For what is still to be brought up: how far it reaches is not known before its meshes are read, and a crossing whose
    // origin is out of the radius may lie under the bus. A tile more than the radius; what shows is decided by the box
    // of each mesh (apply_editor_visual_distance_cull).
    auto visual_load_in_radius = [&](const float x, const float y) -> bool {
        if (editor_visual_radius_m <= 0.f) return true;
        const float dx = x - camera.target_x, dy = y - camera.target_y, r = editor_visual_radius_m + 300.f;
        return dx * dx + dy * dy <= r * r;
    };
    auto visual_in_radius_spline = [&](const map::SplineInst& sp) -> bool {
        if (editor_visual_radius_m <= 0.f) return true;
        return spline::spline_in_radius_xy(sp, camera.target_x, camera.target_y, editor_visual_radius_m);
    };
    {
        float cx = 0.f, cy = 0.f, fw = 0.f, fh = 0.f;
        input::cursor_to_framebuffer(window, cx, cy, fw, fh);
        float sx = 1.f, sy = 1.f;
        glfwGetWindowContentScale(window, &sx, &sy);
        log::info("editor DPI: content_scale=(" + std::to_string(sx) + "," + std::to_string(sy) +
                  ") fb=" + std::to_string(static_cast<int>(fw)) + "x" + std::to_string(static_cast<int>(fh)));
    }
    log::info("editor cam target=(" + std::to_string(camera.target_x) + "," + std::to_string(camera.target_y) +
              "," + std::to_string(camera.target_z) + ") radius=" + std::to_string(camera.radius) +
              " tile=" + std::to_string(extent) + "m (RMB=goto / RMB-drag=zoom / LMB=pick / MMB=orbit)");

    int selected_object = -1;
    int selected_spline = -1;
    // Last picked/catalog type — kept after deselect so N can spawn the same .sco/.sli.
    std::filesystem::path sticky_sco_path;
    std::filesystem::path sticky_sli_path;

    // global.cfg [entrypoints] edits stay in memory until Ctrl+S / finish_save_job.
    bool entrypoints_dirty = false;
    // Declared early: flush_entrypoints_to_disk_if_dirty lambda references it (set later on Ctrl+S).
    bool save_overwrite_original = false;

    auto sync_object_entrypoint_to_global = [&](const map::MapObjectInst& o, std::int32_t gx, std::int32_t gy) {
        const auto* sco = sco::load_sco(o.sco_path);
        if (!sco || sco->special != sco::ScoSpecial::EntryPoint) return;
        map::EntryPoint ep{};
        ep.type = 0;
        ep.id = o.id;
        ep.link_id = 0;
        // (the object is in editor metres; global.cfg takes them from its tile's corner, in the file's own metres)
        if (const auto at = world::find_existing_tile_at_world(cfg.global, o.position.x + tile_ox, o.position.y + tile_oy)) {
            gx = at->grid_x;
            gy = at->grid_y;
        }
        const auto ep_o = map::tile_origin_xy(world.tile_layout(), gx, gy);
        ep.position = o.position;
        ep.position.x += tile_ox;
        ep.position.y += tile_oy;
        ep.position_local = ep.position;
        const auto ep_in = map::tile_fit(cfg.global, gy).to_file(ep.position.x - ep_o.first, ep.position.y - ep_o.second);
        ep.position_local.x = static_cast<float>(ep_in.first);
        ep.position_local.y = static_cast<float>(ep_in.second);
        {
            const float yaw = o.rotation_deg.x * 0.01745329251f * 0.5f;
            ep.rotation_quat.x = 0.f;
            ep.rotation_quat.y = std::sin(yaw);
            ep.rotation_quat.z = 0.f;
            ep.rotation_quat.w = std::cos(yaw);
        }
        ep.category = map::entrypoint_category_for_tile(cfg.global, gx, gy);
        if (!o.strings.empty() && !o.strings[0].empty())
            ep.name = o.strings[0];
        else
            ep.name = omsi::path_utf8(o.sco_path.stem());
        map::upsert_global_entrypoint(cfg.global, ep);
        entrypoints_dirty = true;
        panel.set_entrypoints(cfg.global.entrypoints);
        log::info("entrypoint sync (mem) id=" + std::to_string(ep.id) + " cat=" + std::to_string(ep.category) +
                  " name=\"" + ep.name + "\"");
    };

    // [NextIDCode] of global.cfg: the first id that no object or street of the whole map has, loaded or not. The highest one
    // loaded + 1 was mostly somebody's in a tile that was not: that one was left out when its tile came in, and lost with the
    // next save. raise_to > 0: writes it down there. 0: it is not told.
    const auto next_id_code = [](const std::filesystem::path& file, std::int32_t raise_to) -> std::int32_t {
        std::string b;
        {
            std::ifstream in(file, std::ios::binary);
            b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        const bool u16 = b.size() > 1 && b[0] == '\xff' && b[1] == '\xfe';
        const std::size_t w = u16 ? 2 : 1;
        const auto wide = [u16](const std::string& s) {
            std::string o;
            for (const char c : s) {
                o += c;
                if (u16) o += '\0';
            }
            return o;
        };
        std::size_t at = b.find(wide("[NextIDCode]"));
        if (at != std::string::npos) at = b.find(wide("\n"), at);
        if (at == std::string::npos) return 0;
        at += w;
        std::size_t e = at;
        std::string n;
        while (e + w <= b.size() && b[e] >= '0' && b[e] <= '9' && (!u16 || b[e + 1] == '\0')) n += b[e], e += w;
        const long long was = n.empty() || n.size() > 10 ? 0 : std::atoll(n.c_str());
        if (was <= 0 || was >= 0x7fffffffLL) return 0;
        if (raise_to <= was) return static_cast<std::int32_t>(was);
        b.replace(at, e - at, wide(std::to_string(raise_to)));
        omsi::fsutil::break_link(file);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(b.data(), static_cast<std::streamsize>(b.size()));
        return out ? raise_to : 0;
    };
    std::int32_t id_saved = cfg.beamng ? 0 : next_id_code(cfg.global.global_cfg_path, 0), id_floor = id_saved;
    auto flush_entrypoints_to_disk_if_dirty = [&]() {
        if (!view_only && id_saved > 0 && id_floor > id_saved) {
            if (cfg.workspace && map::workspace_prepare_global_cfg_for_write(*cfg.workspace)) cfg.global.global_cfg_path = cfg.workspace->actual_global_cfg;
            if (const std::int32_t n = next_id_code(cfg.global.global_cfg_path, id_floor); n > 0) id_saved = n;
            else log::warn("global.cfg [NextIDCode] not saved");
        }
        if (!entrypoints_dirty) return;
        if (cfg.global.global_cfg_path.empty()) {
            log::warn("entrypoint save skipped — no global_cfg_path");
            return;
        }
        bool ok = map::save_global_entrypoints(cfg.global.global_cfg_path, cfg.global.entrypoints);
        // When user chose "replace original", also write live maps/<Name>/global.cfg (not only *_actual).
        if (ok && save_overwrite_original) {
            std::filesystem::path live_cfg;
            if (cfg.workspace && !cfg.workspace->actual_dir.empty()) {
                const auto live_dir = map::workspace_live_map_dir(*cfg.workspace);
                if (!live_dir.empty()) live_cfg = live_dir / "global.cfg";
            }
            if (live_cfg.empty()) {
                const auto live_dir = map::live_map_dir_from_folder(cfg.global.root);
                if (!live_dir.empty()) live_cfg = live_dir / "global.cfg";
            }
            if (!live_cfg.empty() && live_cfg != cfg.global.global_cfg_path) {
                map::backup_file_timestamped_bak(live_cfg);
                if (!map::save_global_entrypoints(live_cfg, cfg.global.entrypoints)) {
                    log::warn("global.cfg live entrypoints save failed: " + omsi::path_utf8(live_cfg));
                    ok = false;
                } else {
                    log::info("global.cfg entrypoints saved to live " + omsi::path_utf8(live_cfg));
                }
            }
        }
        if (ok) {
            entrypoints_dirty = false;
            log::info("global.cfg entrypoints saved count=" +
                      std::to_string(cfg.global.entrypoints.size()));
        } else {
            log::warn("global.cfg entrypoints save failed");
        }
    };



    auto fill_sco_map_extras = [&](map::MapObjectInst& o) {
        const auto* sco = sco::load_sco(o.sco_path);
        if (!sco) return;
        if (sco->tree.valid && (o.obj_type != 4 || o.tree_texture.empty())) {
            // OMSI TFileObject.initstrings case 6: texture from the .sco, height and ratio at random inside the
            // [tree] ranges, written with 3 decimals ("8.243", "0.888")
            static std::mt19937 s_tree_rng{std::random_device{}()};
            auto pick = [&](float lo, float hi, float fallback) {
                if (!(hi > 0.f) || !(lo > 0.f)) return fallback;
                if (hi < lo) std::swap(lo, hi);
                const float v = lo + (hi - lo) * std::uniform_real_distribution<float>(0.f, 1.f)(s_tree_rng);
                return std::round(v * 1000.f) / 1000.f;
            };
            o.obj_type = 4;
            o.tree_texture = sco->tree.texture;
            o.tree_height = pick(sco->tree.height_min, sco->tree.height_max, sco->tree.height);
            o.tree_aspect = pick(sco->tree.ratio_min, sco->tree.ratio_max, sco->tree.ratio);
            // "Fixed size": the last tree edited in the inspector, not a random size
            const auto& tst = panel.imgui_state();
            if (tst.tree_fixed_size && tst.tree_last_h > 0.01f) o.tree_height = tst.tree_last_h;
            if (tst.tree_fixed_size && tst.tree_last_ratio > 0.01f) o.tree_aspect = tst.tree_last_ratio;
        } else if (!sco->tree.valid && o.obj_type == 4) {
            o.obj_type = 0; // replaced by a non-tree: no texture / height / ratio lines any more
            o.tree_texture.clear();
        }
        const int n = sco->extra_text_slots();
        if (n <= 0) return;
        while (static_cast<int>(o.strings.size()) < n) o.strings.emplace_back();
        if (o.string_line_count < n) o.string_line_count = n;
        // A new stop: with its numbers empty nobody gets on or off there (at most / at least getting on, getting off).
        if (sco->special == sco::ScoSpecial::Busstop && o.strings.size() >= 4 && o.strings[1].empty() && o.strings[2].empty() && o.strings[3].empty())
            o.strings[1] = "10", o.strings[2] = "0", o.strings[3] = "10";
    };

    auto spline_attach_entry_for_object = [&](const std::int32_t oid) -> std::optional<std::size_t> {
        const auto it = spline_attach_obj_to_entry.find(oid);
        if (it == spline_attach_obj_to_entry.end()) return std::nullopt;
        return it->second;
    };
    auto spline_attach_group_object_ids = [&](const std::size_t entry_i) {
        std::vector<std::int32_t> ids;
        for (const auto& kv : spline_attach_obj_to_entry)
            if (kv.second == entry_i) ids.push_back(kv.first);
        if (entry_i < edit_spline_attachments.size()) {
            const std::int32_t primary = edit_spline_attachments[entry_i].att.instance_id;
            if (primary > 0 &&
                std::find(ids.begin(), ids.end(), primary) == ids.end())
                ids.push_back(primary);
        }
        return ids;
    };
    auto highlight_spline_attach_group = [&](const std::size_t entry_i, const float amt, const float r,
                                             const float g, const float b) {
        auto ids = spline_attach_group_object_ids(entry_i); // (one walk over the places for all of them, each picture)
        if (ids.empty()) return;
        std::sort(ids.begin(), ids.end());
        for (const auto& sp : scene_places)
            if (sp.alive && std::binary_search(ids.begin(), ids.end(), sp.object_id))
                renderer.set_chunk_highlight(sp.chunk, amt, r, g, b);
    };

    // OMSI panel: tile-local XY = world − tile_origin (invariant across editor recenter).
    auto editor_to_world_xy = [&](const float ex, const float ey) {
        return std::pair{ex + tile_ox, ey + tile_oy};
    };
    auto world_to_editor_xy = [&](const float wx, const float wy) {
        return std::pair{wx - tile_ox, wy - tile_oy};
    };
    auto tile_local_from_world = [&](const float wx, const float wy, const std::int32_t gx,
                                     const std::int32_t gy) {
        const auto o = map::tile_origin_xy(world.tile_layout(), gx, gy);
        const auto p = map::tile_fit(cfg.global, gy).to_file(wx - o.first, wy - o.second); // (the .map file's numbers)
        return std::pair{static_cast<float>(p.first), static_cast<float>(p.second)};
    };
    auto world_from_tile_local = [&](const float lx, const float ly, const std::int32_t gx,
                                     const std::int32_t gy) {
        const auto o = map::tile_origin_xy(world.tile_layout(), gx, gy);
        const auto p = map::tile_fit(cfg.global, gy).to_grid(lx, ly);
        return std::pair{static_cast<float>(p.first) + o.first, static_cast<float>(p.second) + o.second};
    };
    auto tile_at_world_xy = [&](const float wx, const float wy) {
        if (const auto ref = world::find_existing_tile_at_world(cfg.global, wx, wy))
            return std::pair{ref->grid_x, ref->grid_y};
        for (const auto& tile : world.tiles()) {
            float size_m = map::kStandardTileMeters;
            if (const auto* m = world.tile_layout().find_grid(tile.grid_x, tile.grid_y)) size_m = m->size_meters;
            const auto o = map::tile_origin_xy(world.tile_layout(), tile.grid_x, tile.grid_y);
            if (wx >= o.first - 1.f && wy >= o.second - 1.f && wx <= o.first + size_m + 1.f &&
                wy <= o.second + size_m + 1.f)
                return std::pair{tile.grid_x, tile.grid_y};
        }
        return std::pair{tile_gx, tile_gy};
    };
    // Lengths on a [worldcoordinates] map are held scaled onto the grid (map::fit_tile_to_grid): the panel shows and
    // takes the file's metres, so a length typed as 100 is written as 100. 1 on classic maps.
    auto spline_file_k = [&](const map::SplineInst& s) -> float {
        if (!cfg.global.world_coordinates) return 1.f;
        const auto at = tile_at_world_xy(s.position.x + tile_ox, s.position.y + tile_oy);
        return static_cast<float>(map::tile_fit(cfg.global, at.second).k());
    };
    auto attach_file_k = [&](const EditSplineAttachmentEntry& e) -> float {
        return static_cast<float>(map::tile_fit(cfg.global, e.tile_gy).k());
    };
    auto object_home_tile = [&](const std::int32_t oid, const float wx, const float wy) {
        if (const auto it = spline_attach_obj_to_entry.find(oid); it != spline_attach_obj_to_entry.end()) {
            if (it->second < edit_spline_attachments.size())
                return std::pair{edit_spline_attachments[it->second].tile_gx,
                                 edit_spline_attachments[it->second].tile_gy};
        }
        return tile_at_world_xy(wx, wy);
    };
    // (diagnostics, FEDITOR_WATCH_SCO=1: they go over every object, six times a load - with their names paged out to the
    //  disk the first of them held a picture up for 190 ms)
    static const bool s_watch_scos = std::getenv("FEDITOR_WATCH_SCO") != nullptr;
    auto log_watch_scos = [&](std::string_view tag) {
        if (!s_watch_scos) return;
        for (const auto& o : edit_objects) {
            const std::string fname = omsi::path_utf8(o.sco_path.filename());
            if (o.id != 9 && fname.find("NAZCA") == std::string::npos) continue;
            const auto [wx, wy] = editor_to_world_xy(o.position.x, o.position.y);
            const auto [hgx, hgy] = object_home_tile(o.id, wx, wy);
            const auto [lx, ly] = tile_local_from_world(wx, wy, hgx, hgy);
            log::info("watchSco tag=" + std::string(tag) + " id=" + std::to_string(o.id) + " sco=" + fname +
                      " editor=(" + std::to_string(o.position.x) + "," + std::to_string(o.position.y) + ")" +
                      " world=(" + std::to_string(wx) + "," + std::to_string(wy) + ") local=(" +
                      std::to_string(lx) + "," + std::to_string(ly) + ") home=(" + std::to_string(hgx) + "," +
                      std::to_string(hgy) + ") session_ox=" + std::to_string(tile_ox));
        }
    };

    auto show_object_at = [&](std::size_t idx) {
        if (idx >= edit_objects.size()) return;
        const auto& o = edit_objects[idx];
        sticky_sco_path = o.sco_path;
        panel.remember_catalog_path(o.sco_path);
        const auto [wx, wy] = editor_to_world_xy(o.position.x, o.position.y);
        const auto [home_gx, home_gy] = object_home_tile(o.id, wx, wy);
        const auto [local_x, local_y] = tile_local_from_world(wx, wy, home_gx, home_gy);
        ui::EditorObjectProps p{};
        p.valid = true;
        p.id = o.id;
        p.varparent_id = o.varparent_id;
        p.sco_name = omsi::path_utf8(o.sco_path.filename());
        p.x = local_x;
        p.y = local_y;
        p.z = o.position.z; // map offset above terrain (OMSI map.cfg Z)
        p.rot = o.rotation_deg.x;
        p.pitch = o.rotation_deg.y;
        p.bank = o.rotation_deg.z;
        p.spline_align_terrain = o.align_terrain;
        p.strings = o.strings;
        p.text_slot_count = o.string_line_count;
        if (p.text_slot_count <= 0 && !o.strings.empty())
            p.text_slot_count = static_cast<int>(o.strings.size());
        while (static_cast<int>(p.strings.size()) < p.text_slot_count) p.strings.emplace_back();
        for (const auto& a : edit_attachments) {
            if (a.child_id == o.id) {
                p.parent_id = a.parent_id;
                p.attach_kind = ui::EditorObjectProps::AttachKind::AttachObj;
                p.attach_point = a.attach_point_index;
                // (its own turn, over its parent's: what the .map holds and the panel changes)
                p.rot = a.extra_rot_x, p.pitch = a.extra_rot_y2, p.bank = a.extra_rot_z;
                p.spline_align_terrain = p.spline_align_terrain || a.align_terrain;
                if (p.varparent_id == 0) p.varparent_id = a.varparent_id;
                p.text_slot_count = a.object_text_line_count;
                if (p.text_slot_count <= 0)
                    p.text_slot_count = static_cast<int>(a.object_text_lines.size());
                p.strings = a.object_text_lines;
                while (static_cast<int>(p.strings.size()) < p.text_slot_count) p.strings.emplace_back();
                break;
            }
        }
        if (const auto sa_it = spline_attach_obj_to_entry.find(o.id); sa_it != spline_attach_obj_to_entry.end()) {
            if (sa_it->second < edit_spline_attachments.size()) {
                const auto& entry = edit_spline_attachments[sa_it->second];
                p.id = entry.att.instance_id;
                p.attach_kind = ui::EditorObjectProps::AttachKind::SplineAttach;
                p.spline_repeat_step = entry.att.repeat_step / attach_file_k(entry);
                p.spline_repeat_range = entry.att.repeat_range / attach_file_k(entry);
                p.spline_index = entry.att.spline_index;
                p.parent_spline_id = entry.parent_spline_id;
                p.text_slot_count = entry.att.object_text_line_count;
                if (p.text_slot_count <= 0)
                    p.text_slot_count = static_cast<int>(entry.att.object_text_lines.size());
                if (const auto sco_sa = sco::load_sco(o.sco_path))
                    if (p.text_slot_count < sco_sa->extra_text_slots())
                        p.text_slot_count = sco_sa->extra_text_slots();
                p.strings = entry.att.object_text_lines;
                while (static_cast<int>(p.strings.size()) < p.text_slot_count) p.strings.emplace_back();
                if (const map::SplineInst* sp = resolve_edit_spline_for_attach(entry)) {
                    const auto panel_coords = map::spline_attach_to_panel(*sp, entry.att);
                    p.x = panel_coords.x;
                    p.y = panel_coords.y;
                    p.z = panel_coords.z;
                    p.rot = panel_coords.rot;
                    p.pitch = entry.att.rotation_x;
                    p.bank = entry.att.rotation_z;
                    p.spline_tangential = entry.att.tangential;
                    p.spline_align_terrain = entry.att.align_terrain;
            const auto along = map::enumerate_spline_attachment_along_chain(entry.att, *sp, edit_splines);
                    p.spline_attach_count = static_cast<int>(along.size());
                    p.parent_spline_id = sp->id;
                    log::info("splineAttach panel id=" + std::to_string(o.id) + " count=" +
                              std::to_string(p.spline_attach_count) + " offsetAlong=" +
                              std::to_string(entry.att.offset_along) + " localLength=" +
                              std::to_string(map::spline_local_length(*sp)) + " startAlong=" +
                              std::to_string(entry.att.offset_along - map::spline_local_length(*sp)) +
                              " step=" + std::to_string(entry.att.repeat_step) + " range=" +
                              std::to_string(entry.att.repeat_range));
                } else if (entry.att.repeat_step > 0.001f && entry.att.repeat_range > 0.001f)
                    p.spline_attach_count =
                        static_cast<int>(entry.att.repeat_range / entry.att.repeat_step + 0.999f);
                else
                    p.spline_attach_count = 1;
                if (p.varparent_id == 0) p.varparent_id = entry.att.varparent_id;
            }
        }
        std::string tags;
        if (const auto sco = sco::load_sco(o.sco_path)) {
            p.string_labels = sco->string_var_names;
            if (p.attach_kind != ui::EditorObjectProps::AttachKind::SplineAttach) {
                if (p.text_slot_count <= 0 && !p.strings.empty())
                    p.text_slot_count = static_cast<int>(p.strings.size());
                // every line the .sco declares shows, even when the .map stored fewer
                p.text_slot_count = (std::max)(p.text_slot_count, sco->extra_text_slots());
                while (static_cast<int>(p.strings.size()) < p.text_slot_count) p.strings.emplace_back();
            }
            if (p.attach_kind == ui::EditorObjectProps::AttachKind::None && o.obj_type == 4) {
                // a tree's own stringvars first, as OMSI stores them: texture / height / ratio
                auto f3 = [](float v) {
                    char b[32];
                    std::snprintf(b, sizeof(b), "%.3f", v);
                    return std::string(b);
                };
                std::vector<std::string> head = {o.tree_texture, f3(o.tree_height), f3(o.tree_aspect)};
                p.strings.insert(p.strings.begin(), head.begin(), head.end());
                p.text_slot_count += 3;
                std::vector<std::string> lab = {omsi::ui::i18n::tr_lit("Textura del arbol"), omsi::ui::i18n::tr_lit("Altura (m)"), omsi::ui::i18n::tr_lit("Proporcion ancho/alto")};
                for (const auto& l : p.string_labels) lab.push_back(l);
                p.string_labels = std::move(lab);
                p.tree_prefix = 3;
            }
            if (sco->abs_height) tags += " [absHeight]";
            if (sco->special == sco::ScoSpecial::HelpArrow) tags += " [helparrow]";
            if (sco->special == sco::ScoSpecial::TrafficLight) tags += " [trafficlight]";
            if (sco->traffic_lights_group) tags += " [traffic_lights_group]";
            if (!sco->script_files.empty()) tags += " [script]";
            if (!sco->lights.empty()) tags += " [light_enh]";
            if (sco->special == sco::ScoSpecial::TrafficLight) {
                p.string_labels = {omsi::ui::i18n::tr_lit("Nr. Traffic Light")};
                if (p.text_slot_count <= 0) p.text_slot_count = 1;
                while (static_cast<int>(p.strings.size()) < p.text_slot_count) p.strings.emplace_back();
                const std::int32_t vp = o.varparent_id != 0 ? o.varparent_id : p.varparent_id;
                if (vp != 0) {
                    for (const auto& po : edit_objects) {
                        if (po.id != vp) continue;
                        if (const auto psco = sco::load_sco(po.sco_path); psco && psco->traffic_lights_group) {
                            for (const auto& tl : psco->traffic_lights_group->lights)
                                p.traffic_light_names.push_back(tl.name);
                        }
                        break;
                    }
                }
            }
        }
        // Selecting must not restomp GPU: previous path rebuilt the world matrix without
        // o3d-root / tree scale and re-added terrain, so clicks made meshes jump or vanish.
        {
            bool any_gpu = false;
            int n_places = 0;
            for (auto& sp : scene_places) {
                if (sp.object_id != o.id) continue;
                ++n_places;
                const bool has_gpu = sp.alive && renderer.chunk_has_gpu(sp.chunk);
                log::info("select gpu id=" + std::to_string(o.id) + " sco=" + omsi::path_utf8(o.sco_path.filename()) +
                          " place alive=" + (sp.alive ? "1" : "0") + " pinned=" + (sp.pinned ? "1" : "0") +
                          " tile=(" + std::to_string(sp.tile_gx) + "," + std::to_string(sp.tile_gy) +
                          ") proto=" + (gpu_proto_chunks.count(sp.chunk) ? "1" : "0") + " " +
                          renderer.chunk_debug_line(sp.chunk));
                if (sp.alive && !has_gpu) {
                    log::warn("select: ScenePlace alive WITHOUT GPU buffers id=" + std::to_string(o.id) +
                              " chunk=" + std::to_string(sp.chunk) + " (released/clone of released proto)");
                    sp.alive = false;
                    renderer.set_chunk_visible(sp.chunk, false);
                }
                if (has_gpu) any_gpu = true;
            }
            if (!any_gpu) {
                log::warn("select: no GPU ScenePlace for id=" + std::to_string(o.id) + " sco=" +
                          omsi::path_utf8(o.sco_path.filename()) + " places=" + std::to_string(n_places) +
                          " sa=" + (spline_attach_spawn_ids.count(o.id) ? "1" : "0") + " — trying force spawn");
                auto& mut = edit_objects[idx];
                const auto [tgx, tgy] = tile_grid_for_object_id(mut.id);
                spawn_one_object_gpu(mut, tgx, tgy);
                if (object_has_alive_gpu(mut.id))
                    log::info("select: force-spawned GPU meshes for id=" + std::to_string(mut.id));
            }
        }
        panel.show_object(p);
        bool abs_z = false;
        if (const auto sco = sco::load_sco(o.sco_path)) abs_z = sco::skip_terrain_add(*sco);
        for (const auto& a : edit_attachments)
            if (a.child_id == o.id) {
                abs_z = true;
                tags += " [attachObj]";
                break;
            }
        if (spline_attach_spawn_ids.count(o.id)) tags += " [splineAttach]";
        if (o.varparent_id != 0) {
            tags += " [varparent=" + std::to_string(o.varparent_id) + "]";
            const map::MapObjectInst* vp = nullptr;
            for (const auto& po : edit_objects) {
                if (po.id == o.varparent_id) {
                    vp = &po;
                    break;
                }
            }
            if (vp)
                tags += " parent_sco=" + omsi::path_utf8(vp->sco_path.filename());
            else
                tags += " parent_missing";
        }
        const float terr = abs_z ? 0.f : sample_terrain_editor_xy(o.position.x, o.position.y);
        const float world_z = o.position.z + terr;
        char buf[320]{};
        std::snprintf(buf, sizeof(buf),
                      "id=%d %s  tile=(%d,%d)  local=(%.3g,%.3g)  world=(%.3g,%.3g)  editor=(%.3g,%.3g)  "
                      "z_map=%.3g  terr=%.3g  world_z=%.3g%s",
                      o.id, omsi::path_utf8(o.sco_path.filename()).c_str(), home_gx, home_gy,
                      static_cast<double>(local_x), static_cast<double>(local_y),
                      static_cast<double>(wx), static_cast<double>(wy),
                      static_cast<double>(o.position.x), static_cast<double>(o.position.y),
                      static_cast<double>(o.position.z), static_cast<double>(terr),
                      static_cast<double>(world_z), tags.c_str());
        panel.set_selection_text(buf);
        if (o.id == 9 || omsi::path_utf8(o.sco_path.filename()).find("NAZCA") != std::string::npos)
            log_watch_scos("panelShow");
    };
    auto apply_varparent = [&](map::MapObjectInst& child, std::int32_t parent_code) {
        child.varparent_id = parent_code;
        for (auto& a : edit_attachments) {
            if (a.child_id == child.id) a.varparent_id = parent_code;
        }
        if (const auto sa_it = spline_attach_obj_to_entry.find(child.id);
            sa_it != spline_attach_obj_to_entry.end() && sa_it->second < edit_spline_attachments.size())
            edit_spline_attachments[sa_it->second].att.varparent_id = parent_code;
        scenery_scripts.sync(edit_objects, cfg.omsi_root);
    };
    auto show_spline_attachment_entry = [&](std::size_t entry_i) {
        if (entry_i >= edit_spline_attachments.size()) return;
        const auto& entry = edit_spline_attachments[entry_i];
        std::size_t pick_i = static_cast<std::size_t>(-1);
        for (std::size_t i = 0; i < edit_objects.size(); ++i) {
            const auto ei = spline_attach_entry_for_object(edit_objects[i].id);
            if (!ei || *ei != entry_i) continue;
            if (edit_objects[i].id == entry.att.instance_id) {
                pick_i = i;
                break;
            }
            if (pick_i == static_cast<std::size_t>(-1)) pick_i = i;
        }
        if (pick_i != static_cast<std::size_t>(-1)) {
            selected_object = static_cast<int>(pick_i);
            selected_spline = -1;
            show_object_at(pick_i);
            return;
        }
        selected_object = -1;
        selected_spline = -1;
        sticky_sco_path = entry.att.sco_path;
        panel.remember_catalog_path(entry.att.sco_path);
        ui::EditorObjectProps p{};
        p.valid = true;
        p.id = entry.att.instance_id;
        p.varparent_id = entry.att.varparent_id;
        p.sco_name = omsi::path_utf8(entry.att.sco_path.filename());
        p.attach_kind = ui::EditorObjectProps::AttachKind::SplineAttach;
        p.spline_repeat_step = entry.att.repeat_step / attach_file_k(entry);
        p.spline_repeat_range = entry.att.repeat_range / attach_file_k(entry);
        p.spline_index = entry.att.spline_index;
        p.parent_spline_id = entry.parent_spline_id;
        p.text_slot_count = entry.att.object_text_line_count;
        if (p.text_slot_count <= 0)
            p.text_slot_count = static_cast<int>(entry.att.object_text_lines.size());
        if (const auto sco = sco::load_sco(entry.att.sco_path)) {
            if (p.text_slot_count < sco->extra_text_slots()) p.text_slot_count = sco->extra_text_slots();
            p.string_labels = sco->string_var_names;
        }
        p.strings = entry.att.object_text_lines;
        while (static_cast<int>(p.strings.size()) < p.text_slot_count) p.strings.emplace_back();
        if (const map::SplineInst* sp = resolve_edit_spline_for_attach(entry)) {
            const auto panel_coords = map::spline_attach_to_panel(*sp, entry.att);
            p.x = panel_coords.x;
            p.y = panel_coords.y;
            p.z = panel_coords.z;
            p.rot = panel_coords.rot;
            p.pitch = entry.att.rotation_x;
            p.bank = entry.att.rotation_z;
            // the flags as stored (guessing "tangential" from zero rotations, and leaving AlignTerrain at its
            // default, switched both on whenever the repeat step / range was changed and the entry re-shown)
            p.spline_tangential = entry.att.tangential;
            p.spline_align_terrain = entry.att.align_terrain;
            const auto along = map::enumerate_spline_attachment_along_chain(entry.att, *sp, edit_splines);
            p.spline_attach_count = static_cast<int>(along.size());
            p.parent_spline_id = sp->id;
        }
        if (const auto sco = sco::load_sco(entry.att.sco_path)) p.string_labels = sco->string_var_names;
        panel.show_object(p);
        panel.set_selection_text("splineAttach id=" + std::to_string(entry.att.instance_id) + " " +
                                 omsi::path_utf8(entry.att.sco_path.filename()));
    };
    auto select_spline_attachment_entry = show_spline_attachment_entry;
    auto show_spline_at = [&](std::size_t idx) {
        if (idx >= edit_splines.size()) return;
        const auto& s = edit_splines[idx];
        sticky_sli_path = s.sli_path;
        panel.remember_catalog_path(s.sli_path);
        ui::EditorSplineProps p{};
        p.valid = true;
        p.id = s.id;
        p.sli_name = omsi::path_utf8(s.sli_path.filename());
        p.is_spline_h = s.is_spline_h;
        p.x = s.position.x;
        p.y = s.position.y;
        p.z = s.position.z;
        p.rot = s.heading_deg;
        p.skew_start = s.skew_start;
        p.skew_end = s.skew_end;
        p.length = s.length / spline_file_k(s);
        p.radius = s.radius / spline_file_k(s);
        p.start_grad = s.start_grad;
        p.end_grad = s.end_grad;
        p.use_delta_h = s.use_delta_height || s.is_spline_h;
        p.delta_h = s.delta_height;
        p.cant_start = s.cant_start;
        p.cant_end = s.cant_end;
        p.mirror = s.mirror;
        p.terrain_align = static_cast<int>(s.terrain_align);
        p.prev_id = s.prev_id;
        p.next_id = s.next_id;
        p.set_count = s.set_id != 0 ? s.set_count : 0;
        const auto end_s = spline::evaluate_spline(s, s.length);
        panel.show_spline(p);
        panel.set_selection_text("spl id=" + std::to_string(s.id) + " z=" +
                                 std::to_string(s.position.z) + "→" + std::to_string(end_s.z) + " grad=" +
                                 std::to_string(s.start_grad) + "/" + std::to_string(s.end_grad));
        panel.set_spline_track_atten_y(s.position.y);
    };
    auto update_spline_panel_live = [&](std::size_t idx) {
        if (idx >= edit_splines.size()) return;
        const auto& s = edit_splines[idx];
        ui::EditorSplineProps p{};
        p.valid = true;
        p.id = s.id;
        p.sli_name = omsi::path_utf8(s.sli_path.filename());
        p.is_spline_h = s.is_spline_h;
        p.x = s.position.x;
        p.y = s.position.y;
        p.z = s.position.z;
        p.rot = s.heading_deg;
        p.skew_start = s.skew_start;
        p.skew_end = s.skew_end;
        p.length = s.length / spline_file_k(s);
        p.radius = s.radius / spline_file_k(s);
        p.start_grad = s.start_grad;
        p.end_grad = s.end_grad;
        p.use_delta_h = s.use_delta_height || s.is_spline_h;
        p.delta_h = s.delta_height;
        p.cant_start = s.cant_start;
        p.cant_end = s.cant_end;
        p.mirror = s.mirror;
        p.terrain_align = static_cast<int>(s.terrain_align);
        p.prev_id = s.prev_id;
        p.next_id = s.next_id;
        p.set_count = s.set_id != 0 ? s.set_count : 0;
        panel.update_spline_live_values(p);
    };
    // Frame camera on selection — only Numpad `.` (KP_DECIMAL), not on pick.
    auto focus_selection = [&]() {
        if (selected_object >= 0 &&
            static_cast<std::size_t>(selected_object) < edit_objects.size()) {
            const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
            camera.target_x = o.position.x;
            camera.target_y = o.position.y;
            bool abs_z = false;
            if (const auto sco = sco::load_sco(o.sco_path)) abs_z = sco::skip_terrain_add(*sco);
            for (const auto& a : edit_attachments)
                if (a.child_id == o.id) {
                    abs_z = true;
                    break;
                }
            camera.target_z = o.position.z + terrain_add(abs_z, o.position.x, o.position.y);
            camera.radius = (std::min)(camera.radius, 40.f);
            return;
        }
        if (selected_spline >= 0 &&
            static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
            const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
            const auto mid = spline::evaluate_spline(s, s.length * 0.5f);
            camera.target_x = mid.x;
            camera.target_y = mid.y;
            camera.target_z = mid.z;
            camera.radius = (std::min)(camera.radius, 50.f);
        }
    };
    auto find_attach_for_child = [&](std::int32_t id) -> const map::MapAttachObjectInst* {
        for (const auto& a : edit_attachments)
            if (a.child_id == id) return &a;
        return nullptr;
    };
    auto find_edit_obj_mut = [&](std::int32_t id) -> map::MapObjectInst* {
        for (auto& o : edit_objects)
            if (o.id == id) return &o;
        return nullptr;
    };
    auto find_edit_spl_mut = [&](std::int32_t id) -> map::SplineInst* {
        for (auto& s : edit_splines)
            if (s.id == id) return &s;
        return nullptr;
    };
    // cached_sco → sco::load_sco (process-wide cache, no per-call copy).
    // Rebuild attach child GPU pose from parent (world Z already includes terrain).
    auto sync_attach_child_gpu = [&](const map::MapAttachObjectInst& a, map::MapObjectInst& child) {
        map::MapObjectInst* parent = find_edit_obj_mut(a.parent_id);
        if (!parent) return;
        const auto child_sco = sco::load_sco(a.sco_path);
        const float pth = attach_parent_terrain_h(*parent);
        const auto child_world_opt = attach_child_world_matrix(a, parent, nullptr, pth, std::nullopt);
        if (!child_world_opt) return;
        const XMMATRIX child_world = *child_world_opt;
        XMFLOAT4X4 f;
        DirectX::XMStoreFloat4x4(&f, child_world);
        child.position.x = f._41;
        child.position.y = f._42;
        child.position.z = f._43;
        omsi_euler_from_matrix(child_world, child.rotation_deg.x, child.rotation_deg.y, child.rotation_deg.z);
        for (auto& sp : scene_places) {
            // (a dead place is a copy already taken away: waking it up would show the object twice. Shiko215, PR 18)
            if (sp.object_id != child.id || !sp.alive) continue;
            sp.abs_z = true;
            sp.parent_id = a.parent_id;
            sp.tx = child.position.x;
            sp.ty = child.position.y;
            sp.tz = child.position.z;
            XMMATRIX mesh_world = child_world;
            // (each mesh with its own root, as it was put there)
            const std::size_t mi = sp.sco_mesh_index >= 0 ? static_cast<std::size_t>(sp.sco_mesh_index) : 0;
            if (child_sco && mi < child_sco->meshes.size() && child_sco->meshes[mi].is_o3d) {
                if (auto mapped = o3d::load_mapped_shared(child_sco->meshes[mi].mesh_file)) {
                    const auto root = o3d::o3d_unity_root_transform(mapped->mesh().object_rows());
                    mesh_world = ma4_to_xm(root) * child_world;
                }
            }
            const auto wt = store_world_transposed(mesh_world);
            renderer.set_chunk_world_matrix(sp.chunk, wt.data());
            DirectX::XMStoreFloat4x4(&sp.base_world, mesh_world);
            sp.has_base_world = true;
            // [AMPEL] no set_chunk_visible(true) — script mesh_visible owns Red/Yellow/Green
        }
    };
    // What hangs on an object, and what hangs on that, goes with it.
    auto sync_attach_tree = [&](std::int32_t root) {
        std::vector<std::int32_t> at{root};
        for (std::size_t k = 0; k < at.size(); ++k)
            for (const auto& a : edit_attachments) {
                if (a.parent_id != at[k] || std::find(at.begin(), at.end(), a.child_id) != at.end()) continue;
                if (auto* ch = find_edit_obj_mut(a.child_id)) sync_attach_child_gpu(a, *ch);
                at.push_back(a.child_id);
            }
    };
    // [splineAttachement] spawns: root*R*T via append_sco_meshes_at — must not fall through to sco_world_matrix-only sync.
    // Match by sco_mesh_index: .x meshes create one ScenePlace per part (same mesh_index), so a
    // mesh-loop with ++sp_i left unmatched places and Grab looked dead (see unmatched scene_places warn).
    auto sync_spline_attach_gpu = [&](map::MapObjectInst& o) {
        const sco::SceneryObject* sco = cached_sco(o.sco_path);
        if (!sco) return;
        const XMMATRIX base = sco_world_matrix(o, nullptr, 0.f, 0.f, 0.f);
        auto mesh_world_for = [&](int mesh_idx) -> XMMATRIX {
            if (!sco || mesh_idx < 0 || static_cast<std::size_t>(mesh_idx) >= sco->meshes.size()) return base;
            const auto& mesh_ref = sco->meshes[static_cast<std::size_t>(mesh_idx)];
            if (!mesh_ref.is_o3d) return base;
            const auto stem = omsi::path_utf8(mesh_ref.mesh_file.stem());
            if (stem == "empty_lod" || stem == "empty") return base;
            if (auto mapped = o3d::load_mapped_shared(mesh_ref.mesh_file)) {
                const auto root = o3d::o3d_unity_root_transform(mapped->mesh().object_rows());
                return ma4_to_xm(root) * base;
            }
            return base;
        };
        int updated = 0;
        auto apply_place = [&](ScenePlace& sp) {
            const XMMATRIX mesh_world = mesh_world_for(sp.sco_mesh_index);
            renderer.set_chunk_world_matrix(sp.chunk, store_world_transposed(mesh_world).data());
            // [AMPEL] no set_chunk_visible(true) — script mesh_visible owns Red/Yellow/Green
            sp.alive = true;
            sp.abs_z = true;
            sp.tx = o.position.x;
            sp.ty = o.position.y;
            sp.tz = o.position.z;
            DirectX::XMStoreFloat4x4(&sp.base_world, mesh_world);
            sp.has_base_world = true;
            ++updated;
        };
        for (auto& sp : scene_places) {
            if (sp.object_id != o.id || !sp.alive) continue;
            apply_place(sp);
        }
        if (updated == 0) {
            for (std::size_t i = scene_places.size(); i-- > 0;) {
                if (scene_places[i].object_id != o.id) continue;
                apply_place(scene_places[i]);
            }
        }
        if (updated == 0) {
            log::warn("splineAttachGPU sync id=" + std::to_string(o.id) + " sco=" +
                      omsi::path_utf8(o.sco_path.filename()) + " no scene_places");
        }
    };
    auto spline_chain_z_for_attach = [&]() {
        std::unordered_map<std::int32_t, f4f23ma::f32> z;
        for (const auto& s : edit_splines) z[s.id] = s.position.z;
        return z;
    };
    auto compute_spline_index_for_attach = [&](const std::size_t edit_idx, const std::int32_t attach_tile_gx,
                                               const std::int32_t attach_tile_gy) -> std::int32_t {
        if (edit_idx >= edit_splines.size()) return -1;
        const std::int32_t sid = edit_splines[edit_idx].id;
        auto unpack_tk = [](std::int64_t k) -> std::pair<std::int32_t, std::int32_t> {
            return {static_cast<std::int32_t>(k >> 32), static_cast<std::int32_t>(static_cast<std::uint32_t>(k))};
        };
        auto local_on_tile = [&](std::int32_t gx, std::int32_t gy) -> std::int32_t {
            const auto it = tile_local_spline_edit_idx.find(tile_key(gx, gy));
            if (it == tile_local_spline_edit_idx.end()) return -1;
            for (std::size_t li = 0; li < it->second.size(); ++li) {
                if (it->second[li] == edit_idx) return static_cast<std::int32_t>(li);
            }
            for (std::size_t li = 0; li < it->second.size(); ++li) {
                const std::size_t ei = it->second[li];
                if (ei < edit_splines.size() && edit_splines[ei].id == sid)
                    return static_cast<std::int32_t>(li);
            }
            return -1;
        };
        std::int32_t spl_gx = attach_tile_gx;
        std::int32_t spl_gy = attach_tile_gy;
        std::int32_t local_idx = local_on_tile(attach_tile_gx, attach_tile_gy);
        if (local_idx < 0) {
            for (const auto& g : spline_gpu) {
                if (!g.alive || g.id != sid) continue;
                local_idx = local_on_tile(g.tile_gx, g.tile_gy);
                if (local_idx >= 0) {
                    spl_gx = g.tile_gx;
                    spl_gy = g.tile_gy;
                    break;
                }
            }
        }
        if (local_idx < 0) {
            for (const auto& kv : tile_local_spline_edit_idx) {
                const auto [gx, gy] = unpack_tk(kv.first);
                local_idx = local_on_tile(gx, gy);
                if (local_idx >= 0) {
                    spl_gx = gx;
                    spl_gy = gy;
                    break;
                }
            }
        }
        if (local_idx < 0) {
            log::warn("attach spline: no local index sid=" + std::to_string(sid) + " edit_idx=" +
                      std::to_string(edit_idx) + " obj_tile=(" + std::to_string(attach_tile_gx) + "," +
                      std::to_string(attach_tile_gy) + ") idx_tiles=" +
                      std::to_string(tile_local_spline_edit_idx.size()));
            return -1;
        }
        if (spl_gx == attach_tile_gx && spl_gy == attach_tile_gy) return local_idx;
        for (std::size_t gi = 0; gi < global_spline_index.size(); ++gi) {
            const auto& e = global_spline_index[gi];
            if (e.tile_gx == spl_gx && e.tile_gy == spl_gy && e.local_index == local_idx)
                return static_cast<std::int32_t>(gi);
        }
        log::info("attach spline: using tile-local index sid=" + std::to_string(sid) + " local=" +
                  std::to_string(local_idx) + " spl_tile=(" + std::to_string(spl_gx) + "," +
                  std::to_string(spl_gy) + ") obj_tile=(" + std::to_string(attach_tile_gx) + "," +
                  std::to_string(attach_tile_gy) + ")");
        return local_idx;
    };
    auto update_spline_attachment_entry_poses = [&](const std::size_t entry_i,
                                                    std::optional<bool> tangential_follow = std::nullopt) {
        if (entry_i >= edit_spline_attachments.size()) return;
        auto& entry = edit_spline_attachments[entry_i];
        const map::SplineInst* parent = resolve_edit_spline_for_attach(entry);
        if (!parent) return;
        const auto along_list = map::enumerate_spline_attachment_along_chain(entry.att, *parent, edit_splines);
        if (along_list.empty()) return;
        std::vector<std::pair<std::int32_t, std::size_t>> objs;
        for (std::size_t oi = 0; oi < edit_objects.size(); ++oi) {
            const auto& o = edit_objects[oi];
            const auto it = spline_attach_obj_to_entry.find(o.id);
            if (it == spline_attach_obj_to_entry.end() || it->second != entry_i) continue;
            objs.push_back({o.id, oi});
        }
        std::sort(objs.begin(), objs.end(), [&](const auto& a, const auto& b) {
            if (a.first == entry.att.instance_id) return true;
            if (b.first == entry.att.instance_id) return false;
            return a.first < b.first;
        });
        const std::size_t n = (std::min)(objs.size(), along_list.size());
        // OMSI default: yaw = heading + rotation_y. Tangential only when panel explicitly requests it.
        const bool tangential = tangential_follow.value_or(entry.att.tangential);
        bool wrote_att_rot = false;
        for (std::size_t i = 0; i < n; ++i) {
            auto& o = edit_objects[objs[i].second];
            const auto& hit = along_list[i];
            const map::SplineInst* pose_sp = parent;
            for (const auto& s : edit_splines) {
                if (s.id == hit.spline_id) {
                    pose_sp = &s;
                    break;
                }
            }
            const auto pose_chain_z = spline::resolve_spline_mesh_chain_end_z(*pose_sp, spline_chain_z_for_attach());
            const auto pose = map::compute_spline_attachment_pose(*pose_sp, entry.att, hit.along, pose_chain_z,
                                                                tangential);
            o.position.x = pose.x;
            o.position.y = pose.y;
            // AlignTerrain ON: Z from heightfield (OMSI plants the SCO on terrain).
            // AlignTerrain OFF: pure spline surface Z (offset_y included in evaluate).
            if (entry.att.align_terrain)
                o.position.z = sample_terrain_editor_xy(pose.x, pose.y) + entry.att.offset_y;
            else
                o.position.z = pose.z;
            o.rotation_deg.x = pose.yaw_deg;
            o.rotation_deg.y = pose.pitch_deg;
            o.rotation_deg.z = pose.bank_deg;
            if (spawn_align_pitch_bank && !tangential && o.id == entry.att.instance_id) {
                entry.att.rotation_x = o.rotation_deg.y;
                entry.att.rotation_z = o.rotation_deg.z;
                wrote_att_rot = true;
            }
            sync_spline_attach_gpu(o);
        }
        if (wrote_att_rot && spawn_align_pitch_bank && !tangential) {
            for (std::size_t i = 0; i < n; ++i) {
                auto& o = edit_objects[objs[i].second];
                if (o.id == entry.att.instance_id) continue;
                o.rotation_deg.y = entry.att.rotation_x;
                o.rotation_deg.z = entry.att.rotation_z;
                sync_spline_attach_gpu(o);
            }
        }
    };
    auto refresh_spline_attachments_for_spline = [&](const std::int32_t spline_id) {
        for (std::size_t ei = 0; ei < edit_spline_attachments.size(); ++ei) {
            const map::SplineInst* sp = resolve_edit_spline_for_attach(edit_spline_attachments[ei]);
            if (sp && sp->id == spline_id) update_spline_attachment_entry_poses(ei);
        }
    };
    auto apply_spline_attach_from_world_xy = [&](const std::size_t entry_i, const float wx, const float wy,
                                                 const bool update_panel) {
        if (entry_i >= edit_spline_attachments.size()) return;
        auto& entry = edit_spline_attachments[entry_i];
        const map::SplineInst* parent = resolve_edit_spline_for_attach(entry);
        if (!parent) return;
        const auto chain_z = spline::resolve_spline_mesh_chain_end_z(*parent, spline_chain_z_for_attach());
        const auto proj = map::project_point_onto_spline(*parent, wx, wy, chain_z);
        const float len = (std::max)(parent->length, 0.f);
        entry.att.offset_x = proj.lateral_m;
        entry.att.offset_along = map::spline_local_length(*parent) + std::clamp(proj.along_m, 0.f, len);
        update_spline_attachment_entry_poses(entry_i);
        if (!update_panel) return;
        const auto panel_coords = map::spline_attach_to_panel(*parent, entry.att);
        ui::EditorObjectProps p{};
        p.valid = true;
        p.attach_kind = ui::EditorObjectProps::AttachKind::SplineAttach;
        p.id = entry.att.instance_id;
        p.x = panel_coords.x;
        p.y = panel_coords.y;
        p.z = panel_coords.z;
        p.rot = panel_coords.rot;
        p.spline_tangential = entry.att.tangential;
        p.spline_align_terrain = entry.att.align_terrain;
        panel.update_object_live_values(p);
    };
    auto apply_spline_attach_follow_xy = [&](map::MapObjectInst& o, const float wx, const float wy) {
        const auto it = spline_attach_obj_to_entry.find(o.id);
        if (it == spline_attach_obj_to_entry.end()) return;
        apply_spline_attach_from_world_xy(it->second, wx, wy, true);
    };
    auto bind_selected_object_to_spline = [&](const int spline_edit_idx) -> bool {
        if (spline_edit_idx < 0 || static_cast<std::size_t>(spline_edit_idx) >= edit_splines.size()) return false;
        if (selected_object < 0 || static_cast<std::size_t>(selected_object) >= edit_objects.size()) return false;
        auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
        const std::int32_t oid = o.id;
        if (oid <= 0) {
            log::warn("attach spline: object has no instance id");
            return false;
        }
        const auto [wx, wy] = editor_to_world_xy(o.position.x, o.position.y);
        const auto [home_gx, home_gy] = object_home_tile(oid, wx, wy);
        const auto tk = tile_key(home_gx, home_gy);
        std::int32_t tile_spline_count = 0;
        if (const auto it = tile_local_spline_edit_idx.find(tk); it != tile_local_spline_edit_idx.end())
            tile_spline_count = static_cast<std::int32_t>(it->second.size());
        const std::int32_t spline_index =
            compute_spline_index_for_attach(static_cast<std::size_t>(spline_edit_idx), home_gx, home_gy);
        if (spline_index < 0) {
            log::warn("attach spline: spline_index unresolved edit_idx=" + std::to_string(spline_edit_idx) +
                      " tile=(" + std::to_string(home_gx) + "," + std::to_string(home_gy) + ")");
            return false;
        }
        const std::int32_t parent_sid = edit_splines[static_cast<std::size_t>(spline_edit_idx)].id;
        const float ex = o.position.x;
        const float ey = o.position.y;

        edit_attachments.erase(std::remove_if(edit_attachments.begin(), edit_attachments.end(),
                                              [&](const map::MapAttachObjectInst& a) { return a.child_id == oid; }),
                               edit_attachments.end());

        std::size_t entry_i = static_cast<std::size_t>(-1);
        if (const auto sa_it = spline_attach_obj_to_entry.find(oid); sa_it != spline_attach_obj_to_entry.end()) {
            entry_i = sa_it->second;
        } else {
            for (std::size_t ei = 0; ei < edit_spline_attachments.size(); ++ei) {
                if (edit_spline_attachments[ei].att.instance_id != oid) continue;
                entry_i = ei;
                break;
            }
        }
        if (entry_i == static_cast<std::size_t>(-1)) {
            edit_spline_attachments.push_back({});
            entry_i = edit_spline_attachments.size() - 1;
        }

        auto& entry = edit_spline_attachments[entry_i];
        entry.att.sco_path = o.sco_path;
        entry.att.instance_id = oid;
        entry.att.spline_index = spline_index;
        entry.att.object_text_lines = o.strings;
        entry.att.object_text_line_count = o.string_line_count;
        entry.att.varparent_id = o.varparent_id;
        // Keep existing repeater fields if reusing a map entry; clear for fresh free→SA.
        if (!spline_attach_spawn_ids.count(oid)) {
            entry.att.repeat_step = 0.f;
            entry.att.repeat_range = 0.f;
            entry.att.rotation_y = 0.f;
            entry.att.rotation_x = 0.f;
            entry.att.rotation_z = 0.f;
        }
        entry.tile_gx = home_gx;
        entry.tile_gy = home_gy;
        entry.tile_spline_count = tile_spline_count;
        entry.parent_spline_id = parent_sid;

        // Convert / rebind in place — keep existing GPU places (no kill/respawn).
        spline_attach_obj_to_entry[oid] = entry_i;
        spline_attach_spawn_ids.insert(oid);
        sa_spawned_entries.insert(entry_i);
        sa_spawn_queued.erase(entry_i);
        sa_spawn_queue.erase(std::remove(sa_spawn_queue.begin(), sa_spawn_queue.end(), entry_i),
                             sa_spawn_queue.end());
        sa_cpu_by_entry.erase(entry_i);
        sa_spawn_retry_count.erase(entry_i);

        apply_spline_attach_from_world_xy(entry_i, ex, ey, false);
        for (auto& sp : scene_places) {
            if (sp.object_id != oid) continue;
            sp.alive = true;
            sp.abs_z = true;
            sp.parent_id = parent_sid;
            // [AMPEL] no set_chunk_visible(true) — script mesh_visible owns Red/Yellow/Green
        }
        sync_spline_attach_gpu(o);
        show_object_at(static_cast<std::size_t>(selected_object));
        log::info("attach spline in-place id=" + std::to_string(oid) + " splineId=" +
                  std::to_string(parent_sid) + " ei=" + std::to_string(entry_i) + " along=" +
                  std::to_string(entry.att.offset_along));
        return true;
    };
    auto purge_spline_attachment_entry = [&](const std::size_t entry_i) {
        if (entry_i >= edit_spline_attachments.size()) return;
        const std::int32_t inst = edit_spline_attachments[entry_i].att.instance_id;
        if (inst > 0) editor_deleted_object_ids.insert(inst);
        std::vector<std::int32_t> oids;
        for (const auto& kv : spline_attach_obj_to_entry) {
            if (kv.second != entry_i) continue;
            oids.push_back(kv.first);
        }
        for (const std::int32_t id : oids) {
            editor_deleted_object_ids.insert(id);
            spline_attach_spawn_ids.erase(id);
            spline_attach_obj_to_entry.erase(id);
            for (auto& sp : scene_places) {
                if (sp.object_id != id) continue;
                sp.alive = false;
                renderer.set_chunk_visible(sp.chunk, false);
            }
            edit_objects.erase(std::remove_if(edit_objects.begin(), edit_objects.end(),
                                              [&](const map::MapObjectInst& o) { return o.id == id; }),
                               edit_objects.end());
        }
        edit_spline_attachments.erase(edit_spline_attachments.begin() +
                                      static_cast<std::ptrdiff_t>(entry_i));
        reindex_spline_attach_obj_to_entry_after_erase(entry_i);
    };
    auto mark_editor_object_deleted = [&](const std::int32_t oid) {
        editor_deleted_object_ids.insert(oid);
        bool on_ground = false; // the ground was cut or raised for it: stamped again without it
        for (const auto& o : edit_objects) on_ground |= o.id == oid && o.align_terrain;
        for (const auto& a : edit_attachments) on_ground |= a.child_id == oid && a.align_terrain;
        if (const auto sa_it = spline_attach_obj_to_entry.find(oid); sa_it != spline_attach_obj_to_entry.end()) {
            on_ground |= sa_it->second < edit_spline_attachments.size() && edit_spline_attachments[sa_it->second].att.align_terrain;
            purge_spline_attachment_entry(sa_it->second);
        }
        if (on_ground) {
            terrain_align_gpu_dirty = true;
            terrain_align_gpu_reload_only = false;
        }
    };
    auto mark_editor_spline_deleted = [&](const std::int32_t sid) {
        editor_deleted_spline_ids.insert(sid);
        for (auto& s : edit_splines) {
            if (s.id == sid && s.terrain_align != 0) { // (the ground stayed cut under a street that was gone)
                terrain_align_gpu_dirty = true;
                terrain_align_gpu_reload_only = false;
            }
            if (s.next_id == sid) s.next_id = 0;
            if (s.prev_id == sid) s.prev_id = 0;
        }
        for (std::size_t ei = edit_spline_attachments.size(); ei-- > 0;) {
            auto& e = edit_spline_attachments[ei];
            if (e.parent_spline_id == sid) {
                editor_deleted_object_ids.insert(e.att.instance_id);
                purge_spline_attachment_entry(ei);
            }
        }
    };
    auto sync_object_gpu = [&](map::MapObjectInst& o) {
        if (bng_sync_hook && bng_sync_hook(o)) return;
        // attachObj children store world Z — never add terrain (that was doubling height).
        if (const auto* att = find_attach_for_child(o.id)) {
            sync_attach_child_gpu(*att, o);
            sync_attach_tree(o.id);
            return;
        }
        if (spline_attach_spawn_ids.count(o.id)) {
            sync_spline_attach_gpu(o);
            return;
        }
        bool abs_z = false;
        bool ground_layer = false;
        bool help_arrow = false;
        float tree_w = 0.f, tree_h = 0.f;
        bool is_tree = false;
        const sco::SceneryObject* sco = cached_sco(o.sco_path);
        if (sco) {
            abs_z = sco::skip_terrain_add(*sco);
            ground_layer = sco_ground_layer(o, *sco);
            help_arrow = sco->special == sco::ScoSpecial::HelpArrow;
            if (sco->tree.valid) {
                is_tree = true;
                tree_h = sco->tree.height;
                float aspect = sco->tree.ratio;
                if (o.obj_type == 4) {
                    if (o.tree_height > 0.01f) tree_h = o.tree_height;
                    if (o.tree_aspect > 0.01f) aspect = o.tree_aspect;
                }
                tree_w = editor::tree_billboard_width(tree_h, aspect, sco->tree.width, sco->tree.ratio);
            }
        }
        // ScenePlace from attach spawn also marks abs_z (safety if edit_attachments stale).
        for (const auto& sp : scene_places) {
            if (sp.alive && sp.object_id == o.id && (sp.parent_id != 0 || sp.abs_z)) {
                abs_z = true;
                break;
            }
        }
        bool z_applied = true;
        float th = terrain_add(abs_z, o.position.x, o.position.y, o.position.z, ground_layer, &z_applied);
        if (!z_applied) {
            // No containing heightfield — freeze prior GPU Z (avoid sink to 0/nearest).
            for (const auto& sp : scene_places) {
                if (!sp.alive || sp.object_id != o.id) continue;
                th = sp.tz - o.position.z;
                break;
            }
        }
        const XMMATRIX base = sco_object_base_matrix(o, th, 0.f, 0.f);
        // A place belongs to the object's current .sco when its label ends with that file name (every spawn path
        // writes it last). After "replace" and its undo the object kept the replacement's meshes alive (the data
        // said the old .sco, the view showed the new one), and undoing a delete revived every dead place of the
        // id - the meshes of each replace before it too (1 mesh became 11). Both branches below (also a .sco the
        // cache cannot give, e.g. the generated casas_*.sco) go by it.
        const std::string cur_sco = omsi::path_utf8(o.sco_path.filename());
        const auto of_cur_sco = [&](const ScenePlace& sp) {
            // (strict: the label's last word is the .sco; every place is born with one)
            if (cur_sco.empty()) return true; // (an object with no .sco: whatever stands in for it)
            if (sp.label.size() <= cur_sco.size() || sp.label[sp.label.size() - cur_sco.size() - 1] != ' ') return false;
            const auto tail = sp.label.substr(sp.label.size() - cur_sco.size());
            return std::equal(tail.begin(), tail.end(), cur_sco.begin(), cur_sco.end(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
        };
        if (!is_tree && sco && !sco->meshes.empty()) {
            std::vector<std::size_t> sp_indices;
            sp_indices.reserve(sco->meshes.size());
            for (std::size_t i = 0; i < scene_places.size(); ++i) {
                auto& sp = scene_places[i];
                if (sp.object_id != o.id || !sp.alive) continue;
                if (of_cur_sco(sp)) {
                    sp_indices.push_back(i);
                } else {
                    sp.alive = false; // (another .sco's mesh: not this object any more)
                    renderer.set_chunk_visible(sp.chunk, false);
                }
            }
            if (sp_indices.empty()) {
                // Undo restore / killed GPU: the newest spawn of its current .sco only. A spawn appends all its places
                // together, in mesh order (the .x parts of one mesh share its index): from the newest place back, until
                // another object's place, an index that goes up (an older spawn) or a mesh index seen again that is not
                // a part of an .x.
                std::size_t newest = scene_places.size();
                for (std::size_t i = scene_places.size(); i-- > 0;)
                    if (scene_places[i].object_id == o.id && of_cur_sco(scene_places[i])) {
                        newest = i;
                        break;
                    }
                if (newest < scene_places.size()) {
                    // copies of one mesh in a spawn: 1 for an .o3d, its parts for an .x (spawn_x_parts: a place per part)
                    const auto parts_of = [&](int mi) -> int {
                        if (mi < 0 || mi >= static_cast<int>(sco->meshes.size()) || sco->meshes[static_cast<std::size_t>(mi)].is_o3d) return 1;
                        const auto& mf = sco->meshes[static_cast<std::size_t>(mi)].mesh_file;
                        static std::unordered_map<std::wstring, int> s_parts;
                        if (const auto it = s_parts.find(mf.native()); it != s_parts.end()) return it->second;
                        auto xf = xfile::load_x_file(mf);
                        if (!xf || xf->parts.empty())
                            for (const auto& cand : {o.sco_path.parent_path() / "model" / mf.filename(), o.sco_path.parent_path() / mf.filename()}) {
                                xf = xfile::load_x_file(cand);
                                if (xf && !xf->parts.empty()) break;
                            }
                        int n = 0;
                        if (xf)
                            for (const auto& p : xf->parts) n += !p.vertices.empty() && !p.indices.empty();
                        return s_parts[mf.native()] = (std::max)(n, 1);
                    };
                    std::unordered_map<int, int> taken;
                    int prev_mi = (std::numeric_limits<int>::max)();
                    for (std::size_t i = newest + 1; i-- > 0;) {
                        const auto& sp = scene_places[i];
                        if (sp.object_id != o.id || !of_cur_sco(sp) || sp.sco_mesh_index > prev_mi) break;
                        if (++taken[sp.sco_mesh_index] > parts_of(sp.sco_mesh_index)) break; // (an older spawn's copy)
                        prev_mi = sp.sco_mesh_index;
                        sp_indices.push_back(i);
                    }
                }
                std::reverse(sp_indices.begin(), sp_indices.end());
            }
            if (sp_indices.empty()) {
                // nothing of this .sco was ever built for it (it was another .sco until now): build it
                const auto [tgx, tgy] = tile_grid_for_object_id(o.id);
                spawn_one_object_gpu(o, tgx, tgy); // (and on: its attached children follow below)
            }
            // Each place knows the .sco mesh it was built from (sco_mesh_index). Matching places to meshes by
            // order put a mesh under another mesh's root transform whenever one had been skipped at spawn: the
            // model sat off its node until it was moved again.
            bool all_indexed = !sp_indices.empty();
            for (const auto pi : sp_indices) {
                const int mi = scene_places[pi].sco_mesh_index;
                all_indexed &= mi >= 0 && mi < static_cast<int>(sco->meshes.size());
            }
            if (all_indexed) {
                for (const auto pi : sp_indices) {
                    auto& sp = scene_places[pi];
                    sp.alive = true;
                    sp.abs_z = abs_z;
                    sp.help_arrow = help_arrow;
                    sp.tx = o.position.x;
                    sp.ty = o.position.y;
                    sp.tz = o.position.z + th;
                    const auto& mr = sco->meshes[static_cast<std::size_t>(sp.sco_mesh_index)];
                    XMMATRIX mesh_world = base;
                    if (mr.is_o3d) {
                        if (auto mapped = o3d::load_mapped_shared(mr.mesh_file)) {
                            const auto root = o3d::o3d_unity_root_transform(mapped->mesh().object_rows());
                            mesh_world = ma4_to_xm(root) * base;
                        }
                    }
                    renderer.set_chunk_world_matrix(sp.chunk, store_world_transposed(mesh_world).data());
                    DirectX::XMStoreFloat4x4(&sp.base_world, mesh_world);
                    sp.has_base_world = true;
                }
                sp_indices.clear(); // (done: the order-based pass below has nothing left)
            }
            std::size_t sp_i = 0;
            for (const auto& mesh_ref : sco->meshes) {
                if (sp_i >= sp_indices.size()) break;
                auto& sp = scene_places[sp_indices[sp_i]];
                sp.alive = true;
                sp.abs_z = abs_z;
                sp.help_arrow = help_arrow;
                sp.tx = o.position.x;
                sp.ty = o.position.y;
                sp.tz = o.position.z + th;
                if (mesh_ref.is_o3d) {
                    const auto stem = omsi::path_utf8(mesh_ref.mesh_file.stem());
                    if (stem == "empty_lod" || stem == "empty") continue;
                    XMMATRIX mesh_world = base;
                    if (auto mapped = o3d::load_mapped_shared(mesh_ref.mesh_file)) {
                        const auto root = o3d::o3d_unity_root_transform(mapped->mesh().object_rows());
                        mesh_world = ma4_to_xm(root) * base;
                    }
                    renderer.set_chunk_world_matrix(sp.chunk, store_world_transposed(mesh_world).data());
                    DirectX::XMStoreFloat4x4(&sp.base_world, mesh_world);
                    sp.has_base_world = true;
                    // [AMPEL] no set_chunk_visible(true) — script mesh_visible owns Red/Yellow/Green
                    ++sp_i;
                } else if (!sco->tree.valid) {
                    renderer.set_chunk_world_matrix(sp.chunk, store_world_transposed(base).data());
                    // the place bounce / mesh animator redraw from base_world: a stale one put the model
                    // back where N spawned it (offset from its node) until it was moved again
                    DirectX::XMStoreFloat4x4(&sp.base_world, base);
                    sp.has_base_world = true;
                    // [AMPEL] no set_chunk_visible(true) — script mesh_visible owns Red/Yellow/Green
                    ++sp_i;
                }
            }
            for (; sp_i < sp_indices.size(); ++sp_i) {
                auto& sp = scene_places[sp_indices[sp_i]];
                sp.alive = true;
                sp.abs_z = abs_z;
                sp.help_arrow = help_arrow;
                sp.tx = o.position.x;
                sp.ty = o.position.y;
                sp.tz = o.position.z + th;
                renderer.set_chunk_world_matrix(sp.chunk, store_world_transposed(base).data());
                DirectX::XMStoreFloat4x4(&sp.base_world, base);
                sp.has_base_world = true;
                // [AMPEL] no set_chunk_visible(true) — script mesh_visible owns Red/Yellow/Green
            }
        } else {
            bool any_alive = false;
            std::size_t newest_dead = static_cast<std::size_t>(-1);
            for (std::size_t i = 0; i < scene_places.size(); ++i) {
                auto& sp0 = scene_places[i];
                if (sp0.object_id != o.id) continue;
                if (!of_cur_sco(sp0)) { // (another .sco's mesh, e.g. that of an undone replace)
                    if (sp0.alive) {
                        sp0.alive = false;
                        renderer.set_chunk_visible(sp0.chunk, false);
                    }
                    continue;
                }
                if (sp0.alive) any_alive = true;
                else newest_dead = i;
            }
            if (!any_alive && newest_dead == static_cast<std::size_t>(-1) && !is_tree) {
                // nothing of this .sco is left for it (only another .sco's, now hidden): build it again, as the
                // branch above does - else the object stayed in the data with nothing drawn
                const auto [tgx, tgy] = tile_grid_for_object_id(o.id);
                spawn_one_object_gpu(o, tgx, tgy);
            }
            for (std::size_t i = 0; i < scene_places.size(); ++i) {
                auto& sp = scene_places[i];
                if (sp.object_id != o.id || !of_cur_sco(sp)) continue;
                // Prefer live GPU; if none, revive only the newest dead place (avoid 0,0,0 ghosts).
                if (any_alive) {
                    if (!sp.alive) continue;
                } else if (i != newest_dead) {
                    continue;
                }
                sp.alive = true;
                sp.abs_z = abs_z;
                sp.help_arrow = help_arrow;
                sp.tx = o.position.x;
                sp.ty = o.position.y;
                sp.tz = o.position.z + th;
                if (is_tree || sp.is_tree) {
                    sp.is_tree = true;
                    if (tree_w > 0.1f) {
                        sp.half_xy = tree_w * 0.5f;
                        sp.height = tree_h;
                    }
                    const float w = (std::max)(0.1f, sp.half_xy * 2.f);
                    const float h = (std::max)(0.1f, sp.height);
                    const XMMATRIX world_m =
                        DirectX::XMMatrixScaling(w, w, h) * sco_world_matrix(o, nullptr, th, 0.f, 0.f);
                    renderer.set_chunk_world_matrix(sp.chunk, store_world_transposed(world_m).data());
                    DirectX::XMStoreFloat4x4(&sp.base_world, world_m);
                    sp.has_base_world = true;
                } else {
                    renderer.set_chunk_world_matrix(sp.chunk, store_world_transposed(base).data());
                    DirectX::XMStoreFloat4x4(&sp.base_world, base);
                    sp.has_base_world = true;
                }
                // [AMPEL] no set_chunk_visible(true) — script mesh_visible owns Red/Yellow/Green
            }
        }
        // Keep attached children glued to parent after parent moves.
        sync_attach_tree(o.id);
    };
    auto find_attach_mut = [&](std::int32_t id) -> map::MapAttachObjectInst* {
        for (auto& a : edit_attachments)
            if (a.child_id == id) return &a;
        return nullptr;
    };
    // The object an attached one hangs on in the end: its [attachObj] is written in that one's tile.
    auto attach_root_id = [&](std::int32_t id) {
        for (int guard = 0; guard < 64; ++guard) {
            const auto* a = find_attach_for_child(id);
            if (!a) break;
            id = a->parent_id;
        }
        return id;
    };

    auto highlight_chunks = [&](const std::vector<std::size_t>& chunks, float amount, float r, float g,
                                   float b) {
        for (const std::size_t c : chunks) renderer.set_chunk_highlight(c, amount, r, g, b);
    };
    // Hover = light yellow, selected = light red.
    constexpr float kHoverAmt = 0.65f, kSelAmt = 0.55f;
    constexpr float kHoverR = 1.f, kHoverG = 0.92f, kHoverB = 0.12f; // yellow hover
    constexpr float kSelR = 1.f, kSelG = 0.08f, kSelB = 0.08f;       // red select (live)
    // O(1) lookup. spline_gpu only ever grows (push_back), so an id->index map plus a "how much of the vector is
    // indexed" watermark stays valid; every hit is re-verified and a failed check falls back to a full rebuild.
    // The old linear scan ran per hover frame and per spline at upload time (O(N^2) with thousands of splines).
    std::unordered_map<std::int32_t, std::size_t> spline_gpu_index;
    std::size_t spline_gpu_indexed = 0;
    auto find_spline_gpu = [&](std::int32_t id) -> SplineGpu* {
        if (spline_gpu_indexed > spline_gpu.size()) {
            spline_gpu_index.clear();
            spline_gpu_indexed = 0;
        }
        auto index_tail = [&]() {
            for (; spline_gpu_indexed < spline_gpu.size(); ++spline_gpu_indexed)
                spline_gpu_index.try_emplace(spline_gpu[spline_gpu_indexed].id, spline_gpu_indexed);
        };
        if (const auto it = spline_gpu_index.find(id); it != spline_gpu_index.end()) {
            if (it->second < spline_gpu.size() && spline_gpu[it->second].id == id) return &spline_gpu[it->second];
            spline_gpu_index.clear(); // stale entry (an id changed): rebuild from scratch
            spline_gpu_indexed = 0;
        }
        index_tail();
        if (const auto it = spline_gpu_index.find(id); it != spline_gpu_index.end()) return &spline_gpu[it->second];
        return nullptr;
    };
    auto highlight_spline_next_chain = [&](std::int32_t sid, float amt, float r, float g, float b) {
        std::unordered_set<std::int32_t> seen;
        for (int hop = 0; sid != 0 && hop < 256; ++hop) {
            if (!seen.insert(sid).second) break;
            if (auto* gpu = find_spline_gpu(sid)) highlight_chunks(gpu->chunks, amt, r, g, b);
            const map::SplineInst* sp = nullptr;
            for (const auto& s : edit_splines) {
                if (s.id == sid) {
                    sp = &s;
                    break;
                }
            }
            if (!sp) break;
            sid = sp->next_id;
        }
    };
    auto set_spline_chunk_offset = [&](std::int32_t id, float dx, float dy, float dz = 0.f) {
        if (auto* g = find_spline_gpu(id)) {
            const auto wt = store_world_transposed(XMMatrixTranslation(dx, dy, dz));
            for (const std::size_t c : g->chunks) renderer.set_chunk_world_matrix(c, wt.data());
        }
    };
    std::unordered_map<std::string, bool> sli_only_editor_cache;
    auto sli_is_only_editor = [&](const std::filesystem::path& sli) -> bool {
        const std::string key = omsi::path_utf8(sli);
        if (const auto it = sli_only_editor_cache.find(key); it != sli_only_editor_cache.end()) return it->second;
        const auto def = spline::load_sli_shared(sli);
        const bool v = def && def->only_editor;
        if (def) sli_only_editor_cache.emplace(key, v); // (not read yet is not a no)
        return v;
    };
    auto spline_mesh_hidden_onlyeditor = [&](const map::SplineInst& s) {
        return panel.imgui_state().hide_onlyeditor_splines && sli_is_only_editor(s.sli_path);
    };
    bool last_hide_onlyeditor_splines = false;
    auto apply_onlyeditor_spline_visibility = [&]() {
        const auto& st = panel.imgui_state();
        const bool hide = st.hide_onlyeditor_splines;
        const std::size_t max_c = renderer.chunk_count();
        int n = 0;
        for (const auto& s : edit_splines) {
            if (!sli_is_only_editor(s.sli_path)) continue;
            SplineGpu* g = find_spline_gpu(s.id);
            if (!g || !g->alive) continue;
            const bool vis = !hide && !st.hidden_spline_ids.count(s.id);
            for (const auto c : g->chunks)
                if (c < max_c) renderer.set_chunk_visible(c, vis);
            ++n;
        }
        log::info(std::string("onlyeditor splines mesh ") + (hide ? "hidden" : "shown") + " n=" +
                  std::to_string(n));
    };
    // Every way a road's mesh comes up (streamed, remeshed, undone, edited) would have to remember the option; a few
    // hundred roads are looked at each frame instead, so a helper that came up is gone within a moment.
    auto keep_onlyeditor_splines_hidden = [&]() {
        const auto& st = panel.imgui_state();
        if (!st.hide_onlyeditor_splines || edit_splines.empty()) return;
        static std::size_t s_at = 0;
        const std::size_t max_c = renderer.chunk_count(), n = (std::min)(edit_splines.size(), std::size_t{400});
        for (std::size_t k = 0; k < n; ++k) {
            if (++s_at >= edit_splines.size()) s_at = 0;
            const auto& s = edit_splines[s_at];
            if (!sli_is_only_editor(s.sli_path)) continue;
            if (const SplineGpu* g = find_spline_gpu(s.id); g && g->alive)
                for (const auto c : g->chunks)
                    if (c < max_c) renderer.set_chunk_visible(c, false);
        }
    };
    std::unordered_map<std::string, std::filesystem::path> spline_tex_resolve_cache;
    auto resolve_spline_tex = [&](const std::filesystem::path& sli, const std::filesystem::path& tex) {
        std::string key = omsi::path_utf8(sli);
        key += '|';
        key += omsi::path_utf8(tex);
        if (const auto it = spline_tex_resolve_cache.find(key); it != spline_tex_resolve_cache.end())
            return it->second;
        std::filesystem::path out{};
        if (const auto r = gfx::dx12::resolve_texture_path(sli, omsi::path_utf8(tex), cfg.omsi_root)) out = *r;
        spline_tex_resolve_cache.emplace(std::move(key), out);
        return out;
    };
    // A strip is only safe to upload when its indices stay inside its vertex array. A stale / half-written
    // strip (worker result for a spline that was undone meanwhile) used to be memcpy'd straight into the GPU
    // heap and crashed inside VCRUNTIME140 (stages apply_spline_gpu_meshes / spline_merge_begin).
    auto spline_meshes_sane = [](const std::vector<spline::SplineMesh>& meshes) -> bool {
        if (meshes.empty() || meshes.size() > 4096) return false;
        for (const auto& m : meshes) {
            const std::size_t nv = m.vertices.size(), ni = m.indices.size();
            if (nv == 0 || ni == 0) continue;
            if (nv > (1u << 26) || ni > (1u << 27) || (ni % 3) != 0) return false;
            for (const auto idx : m.indices)
                if (static_cast<std::size_t>(idx) >= nv) return false;
        }
        return true;
    };
    // Per-spline lookups used at upload time. They were linear scans over edit_splines / every tile index entry
    // for EACH uploaded spline (O(N^2); several ms/spline with thousands of splines on the main thread).
    // Caches are keyed by a cheap fingerprint of the source containers; hits are re-verified and a stale
    // hit or a miss on a changed fingerprint rebuilds once.
    struct SplineLookupCache {
        const void* sp_data = nullptr;
        std::size_t sp_size = 0;
        std::size_t idx_buckets = 0;
        std::size_t idx_total = 0;
        bool valid = false;
        std::unordered_map<std::int32_t, std::size_t> edit_by_id;
        std::unordered_map<std::int32_t, std::pair<std::int32_t, std::int32_t>> home_by_id;
    } spline_lookup;
    auto spline_lookup_rebuild = [&]() {
        spline_lookup.edit_by_id.clear();
        spline_lookup.home_by_id.clear();
        spline_lookup.edit_by_id.reserve(edit_splines.size() * 2 + 1);
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            spline_lookup.edit_by_id.try_emplace(edit_splines[i].id, i);
        std::size_t total = 0;
        for (const auto& kv : tile_local_spline_edit_idx) {
            total += kv.second.size();
            for (const std::size_t ei : kv.second) {
                if (ei >= edit_splines.size()) continue;
                spline_lookup.home_by_id.try_emplace(
                    edit_splines[ei].id,
                    std::pair<std::int32_t, std::int32_t>{static_cast<std::int32_t>(kv.first >> 32),
                                                         static_cast<std::int32_t>(static_cast<std::uint32_t>(kv.first))});
            }
        }
        spline_lookup.sp_data = edit_splines.data();
        spline_lookup.sp_size = edit_splines.size();
        spline_lookup.idx_buckets = tile_local_spline_edit_idx.size();
        spline_lookup.idx_total = total;
        spline_lookup.valid = true;
    };
    auto spline_lookup_fresh = [&]() {
        if (!spline_lookup.valid || spline_lookup.sp_data != edit_splines.data() ||
            spline_lookup.sp_size != edit_splines.size() ||
            spline_lookup.idx_buckets != tile_local_spline_edit_idx.size())
            spline_lookup_rebuild();
    };
    auto find_edit_spline_by_id = [&](std::int32_t id) -> const map::SplineInst* {
        spline_lookup_fresh();
        if (const auto it = spline_lookup.edit_by_id.find(id); it != spline_lookup.edit_by_id.end()) {
            if (it->second < edit_splines.size() && edit_splines[it->second].id == id)
                return &edit_splines[it->second];
            spline_lookup_rebuild(); // stale hit
            if (const auto it2 = spline_lookup.edit_by_id.find(id); it2 != spline_lookup.edit_by_id.end())
                return &edit_splines[it2->second];
        }
        return nullptr;
    };
    auto apply_spline_gpu_meshes = [&](map::SplineInst& s, const std::vector<spline::SplineMesh>& meshes,
                                       bool preview_only, bool stream_upload) -> bool {
        if (meshes.empty()) return false;
        if (!spline_meshes_sane(meshes)) {
            log::warn("apply_spline_gpu_meshes: rejected inconsistent strips id=" + std::to_string(s.id));
            return false;
        }
        const std::string sli_path_copy = omsi::path_utf8(s.sli_path); // keep a local copy; `s` may live in a vector
        (void)sli_path_copy;
        const auto remesh_t0 = std::chrono::steady_clock::now();
        std::optional<float> chain_z;
        if (s.next_id != 0) {
            if (const auto* n = find_edit_spline_by_id(s.next_id))
                chain_z = spline::spline_mesh_chain_end_z(s, n->position.z);
        }
        SplineGpu* gpu = find_spline_gpu(s.id);
        auto spline_home_from_index = [&]() -> std::pair<std::int32_t, std::int32_t> {
            spline_lookup_fresh();
            if (const auto it = spline_lookup.home_by_id.find(s.id); it != spline_lookup.home_by_id.end())
                return it->second;
            return {tile_gx, tile_gy};
        };
        const auto [home_gx, home_gy] = spline_home_from_index();
        const auto t_home = std::chrono::steady_clock::now();
        if (gpu && !gpu->alive) {
            // Streaming already released these chunks. Do not touch the old chunk ids:
            // they have no valid VB/IB anymore and can belong to a recycled spline id.
            gpu->chunks.clear();
            gpu->alive = true;
            gpu->tile_gx = home_gx;
            gpu->tile_gy = home_gy;
        }
        if (!gpu) {
            SplineGpu created{};
            created.id = s.id;
            created.tile_gx = home_gx;
            created.tile_gy = home_gy;
            created.alive = true;
            spline_gpu.push_back(std::move(created));
            gpu = &spline_gpu.back();
        }
        gpu->alive = true;
        gpu->tile_gx = home_gx;
        gpu->tile_gy = home_gy;
        {
            const std::wstring sli_fn = s.sli_path.filename().wstring();
            if (!gpu->sli_filename.empty() && gpu->sli_filename != sli_fn) {
                // Path changed (replace_sli / undo): hide every old strip then drop IDs so
                // replace_textured_mesh cannot leave a mismatched geometry mix visible.
                for (const auto c : gpu->chunks) renderer.set_chunk_visible(c, false);
                gpu->chunks.clear();
            }
            gpu->sli_filename = sli_fn;
        }
        // Stream and editor remesh: never block the UI on GPU fence — textures finish async.
        const bool wait_gpu = false;
        // FIX 2026-09-24 v4: NO purgar chunks a medias (causaba meshes/objetos faltantes).
        // Si algún índice está fuera de rango → ocultar los que se pueda, clear, rebuild full append.
        {
            const std::size_t max_c = renderer.chunk_count();
            bool any_bad = false;
            for (const auto c : gpu->chunks) {
                if (c >= max_c) { any_bad = true; break; }
            }
            if (any_bad) {
                log::warn("remesh full rebuild id=" + std::to_string(s.id) +
                          " (stale chunk ids, max=" + std::to_string(max_c) + ")");
                for (const auto c : gpu->chunks) {
                    if (c < max_c) {
                        renderer.set_chunk_visible(c, false);
                        renderer.set_chunk_wireframe(c, false);
                    }
                }
                gpu->chunks.clear();
            }
        }
        if (stream_upload) {
            for (const auto c : gpu->chunks) {
                if (c < renderer.chunk_count()) {
                    renderer.set_chunk_visible(c, false);
                    renderer.set_chunk_wireframe(c, false);
                }
            }
            gpu->chunks.clear();
            std::vector<omsi::o3d::Vertex> merged_v;
            std::vector<std::uint32_t> merged_i;
            std::vector<omsi::gfx::dx12::ProcMeshSubrange> merged_sub;
            std::size_t vert_reserve = 0;
            std::size_t idx_reserve = 0;
            for (const auto& mesh : meshes) {
                vert_reserve += mesh.vertices.size();
                idx_reserve += mesh.indices.size();
            }
            merged_v.reserve(vert_reserve);
            merged_i.reserve(idx_reserve);
            merged_sub.reserve(meshes.size());
            for (const auto& mesh : meshes) {
                if (mesh.vertices.empty() || mesh.indices.empty()) continue;
                const std::uint32_t v_base = static_cast<std::uint32_t>(merged_v.size());
                const std::uint32_t i_start = static_cast<std::uint32_t>(merged_i.size());
                merged_v.insert(merged_v.end(), mesh.vertices.begin(), mesh.vertices.end());
                for (const auto idx : mesh.indices) merged_i.push_back(idx + v_base);
                omsi::gfx::dx12::ProcMeshSubrange sub{};
                sub.index_start = i_start;
                sub.index_count = static_cast<std::uint32_t>(mesh.indices.size());
                sub.texture_path = resolve_spline_tex(s.sli_path, mesh.texture_path);
                sub.alpha_mode = mesh.alpha_mode;
                merged_sub.push_back(std::move(sub));
            }
            const auto t_merge = std::chrono::steady_clock::now();
            bool uploaded = false;
            if (!merged_v.empty() && !merged_i.empty() && !merged_sub.empty()) {
                uploaded = renderer.append_textured_mesh_merged(
                    merged_v.data(), static_cast<std::uint32_t>(merged_v.size()), merged_i.data(),
                    static_cast<std::uint32_t>(merged_i.size()), merged_sub);
                if (uploaded) {
                    const std::size_t chunk = renderer.chunk_count() - 1;
                    renderer.set_chunk_wireframe(chunk, false);
                    renderer.set_chunk_highlight(chunk, 0.f);
                    const auto wt = store_world_transposed(XMMatrixIdentity());
                    renderer.set_chunk_world_matrix(chunk, wt.data());
                    // Merged strips are tagged "__spline_merged__" and routed to the spline PSO.
                    gpu->chunks.push_back(chunk);
                }
            }
            if (!uploaded) {
                for (std::size_t i = 0; i < meshes.size(); ++i) {
                    const auto& mesh = meshes[i];
                    if (mesh.vertices.empty() || mesh.indices.empty()) continue;
                    const std::filesystem::path tex_path = resolve_spline_tex(s.sli_path, mesh.texture_path);
                    if (!renderer.append_textured_mesh(mesh.vertices.data(),
                                                       static_cast<std::uint32_t>(mesh.vertices.size()),
                                                       mesh.indices.data(),
                                                       static_cast<std::uint32_t>(mesh.indices.size()), tex_path,
                                                       mesh.alpha_mode))
                        continue;
                    const std::size_t chunk = renderer.chunk_count() - 1;
                    renderer.set_chunk_wireframe(chunk, false);
                    renderer.set_chunk_highlight(chunk, 0.f);
                    const auto wt = store_world_transposed(XMMatrixIdentity());
                    renderer.set_chunk_world_matrix(chunk, wt.data());
                    if (mesh.alpha_mode == 0)
                        renderer.set_chunk_render_phase(chunk, omsi::gfx::dx12::WorldRenderPhase::Spline, false, false);
                    gpu->chunks.push_back(chunk);
                }
            }
            const auto t_append = std::chrono::steady_clock::now();
            if (!preview_only && s.terrain_align != 0) terrain_align_gpu_dirty = true;
            if (gpu) {
                const bool hide_mesh = spline_mesh_hidden_onlyeditor(s);
                for (const auto c : gpu->chunks) {
                    renderer.set_chunk_highlight(c, 0.f);
                    if (hide_mesh) renderer.set_chunk_visible(c, false);
                }
            }
            const double remesh_ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - remesh_t0).count();
            if (remesh_ms > 5.0) {
                log::info("SPLINE_SLOW id=" + std::to_string(s.id) + " ms=" + std::to_string(remesh_ms) +
                          " strips=" + std::to_string(meshes.size()) + " stream=1 merged=" +
                          (uploaded ? "1" : "0") + " chunks=" + std::to_string(gpu->chunks.size()) +
                          " home=" + std::to_string(std::chrono::duration<double, std::milli>(t_home - remesh_t0).count()) +
                          " merge=" + std::to_string(std::chrono::duration<double, std::milli>(t_merge - t_home).count()) +
                          " append=" + std::to_string(std::chrono::duration<double, std::milli>(t_append - t_merge).count()));
            }
            return true;
        }
        const std::size_t n = (std::min)(gpu->chunks.size(), meshes.size());
        for (std::size_t i = 0; i < n; ++i) {
            const auto& mesh = meshes[i];
            if (mesh.vertices.empty() || mesh.indices.empty()) {
                log::warn("remesh empty mesh strip id=" + std::to_string(s.id) + " strip=" + std::to_string(i));
                continue;
            }
            // The preview keeps the real texture (the wireframe pass ignores it): dropping it lost the
            // chunk's SRV, and the solid remesh on "place" then stayed white whenever the texture upload
            // queue was busy, until the next remesh (a deselect click). Same texture = SRV reused, free.
            const std::filesystem::path tex_path = resolve_spline_tex(s.sli_path, mesh.texture_path);
            const std::uint8_t alpha = preview_only ? 0 : mesh.alpha_mode;
            const std::size_t ci = gpu->chunks[i];
            if (!renderer.replace_textured_mesh(ci, mesh.vertices.data(),
                                               static_cast<std::uint32_t>(mesh.vertices.size()),
                                               mesh.indices.data(),
                                               static_cast<std::uint32_t>(mesh.indices.size()), tex_path, alpha,
                                               wait_gpu, preview_only)) {
                log::warn("remesh replace failed id=" + std::to_string(s.id) + " strip=" + std::to_string(i));
                // Never leave a failed strip as sticky preview wireframe.
                renderer.set_chunk_visible(ci, false);
                renderer.set_chunk_wireframe(ci, false);
            } else {
                renderer.set_chunk_wireframe(ci, preview_only);
                renderer.set_chunk_highlight(ci, 0.f);
                renderer.set_chunk_visible(ci, true);
                const auto wt = store_world_transposed(XMMatrixIdentity());
                renderer.set_chunk_world_matrix(ci, wt.data());
                if (!preview_only && alpha == 0)
                    renderer.set_chunk_render_phase(ci, omsi::gfx::dx12::WorldRenderPhase::Spline, false, false);
            }
        }
        // Residuos de preview: strips de más → ocultar Y quitar wireframe
        for (std::size_t i = n; i < gpu->chunks.size(); ++i) {
            const std::size_t ci = gpu->chunks[i];
            if (ci >= renderer.chunk_count()) continue;
            renderer.set_chunk_visible(ci, false);
            renderer.set_chunk_wireframe(ci, false);
        }
        // Tras PLACE (no preview): forzar wireframe off en todos los strips activos
        if (!preview_only && gpu) {
            for (std::size_t i = 0; i < n && i < gpu->chunks.size(); ++i) {
                const std::size_t ci = gpu->chunks[i];
                if (ci < renderer.chunk_count())
                    renderer.set_chunk_wireframe(ci, false);
            }
        }
        for (std::size_t i = n; i < meshes.size(); ++i) {
            const auto& mesh = meshes[i];
            const std::filesystem::path tex_path = resolve_spline_tex(s.sli_path, mesh.texture_path);
            const std::uint8_t alpha = preview_only ? 0 : mesh.alpha_mode;
            if (!renderer.append_textured_mesh(mesh.vertices.data(),
                                               static_cast<std::uint32_t>(mesh.vertices.size()),
                                               mesh.indices.data(),
                                               static_cast<std::uint32_t>(mesh.indices.size()), tex_path, alpha)) {
                continue;
            }
            const std::size_t chunk = renderer.chunk_count() - 1;
            renderer.set_chunk_wireframe(chunk, preview_only);
            renderer.set_chunk_highlight(chunk, 0.f);
            const auto wt = store_world_transposed(XMMatrixIdentity());
            renderer.set_chunk_world_matrix(chunk, wt.data());
            if (mesh.alpha_mode == 0)
                renderer.set_chunk_render_phase(chunk, omsi::gfx::dx12::WorldRenderPhase::Spline, false, false);
            gpu->chunks.push_back(chunk);
        }
        if (preview_only) return true;
        if (!stream_upload) {
            const auto remesh_ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - remesh_t0)
                    .count();
            log::info("editor remesh spline id=" + std::to_string(s.id) + " strips=" +
                      std::to_string(meshes.size()) + " len=" + std::to_string(s.length) + " r=" +
                      std::to_string(s.radius) + " ms=" + std::to_string(remesh_ms));
        }
        if (!preview_only && s.terrain_align != 0) terrain_align_gpu_dirty = true;
        if (gpu) {
            const bool hide_mesh = spline_mesh_hidden_onlyeditor(s);
            for (const auto c : gpu->chunks) {
                renderer.set_chunk_highlight(c, 0.f);
                if (hide_mesh) renderer.set_chunk_visible(c, false);
            }
        }
        if (stream_upload) return true;
        // Refresh white/blue end markers for this spline id.
        // FIX 2026-09-23b: no tocar markers con chunk inválido (evita AV READ).
        for (auto& mk : end_markers) {
            if (mk.from_object || mk.owner_id != s.id) continue;
            if (mk.chunk >= renderer.chunk_count()) {
                mk.alive = false;
                continue;
            }
            mk.alive = true;
            float x = 0.f, y = 0.f, z = 0.f;
            float scl = mk.is_path ? 0.16f : kArrowScale;
            if (!mk.is_path) {
                const auto samp = spline::evaluate_spline(s, mk.is_start ? 0.f : s.length, 0.f, 0.f, chain_z);
                x = samp.x;
                y = samp.y;
                z = samp.z + kArrowFloatZ;
                const auto wt = store_world_transposed(
                    arrow_world_matrix(x, y, z, samp.heading_rad, scl));
                renderer.set_chunk_world_matrix(mk.chunk, wt.data());
                renderer.set_chunk_highlight(mk.chunk, 0.95f, 1.f, 1.f, 1.f);
            } else if (const auto def = spline::load_sli_shared(s.sli_path)) {
                if (mk.path_index < 0 || static_cast<std::size_t>(mk.path_index) >= def->paths.size()) continue;
                const auto& pp = def->paths[static_cast<std::size_t>(mk.path_index)];
                const auto samp =
                    spline::evaluate_spline(s, mk.is_start ? 0.f : s.length, pp.lateral, pp.height, chain_z);
                // Path ends: push further outward along lateral (never toward center).
                const float hx = std::sin(samp.heading_rad);
                const float hy = std::cos(samp.heading_rad);
                const float nx = hy, ny = -hx;
                const float lat_sign = (pp.lateral >= 0.f) ? 1.f : -1.f;
                x = samp.x + nx * lat_sign * 0.35f;
                y = samp.y + ny * lat_sign * 0.35f;
                z = samp.z + 0.28f;
            } else
                continue;
            if (mk.is_path) {
                const auto wt = store_world_transposed(DirectX::XMMatrixScaling(scl, scl, scl) *
                                                      XMMatrixTranslation(x, y, z));
                renderer.set_chunk_world_matrix(mk.chunk, wt.data());
                renderer.set_chunk_highlight(mk.chunk, 0.55f, 0.75f, 0.95f, 0.85f);
            }
            // Visibility driven by the per-frame hover loop.
            renderer.set_chunk_visible(mk.chunk, false);
        }
        if (!preview_only && path_rails_spline_commit_hook) path_rails_spline_commit_hook(s.id);
        refresh_spline_attachments_for_spline(s.id);
        return true;
    };
    int spline_chain_follow_guard = 0;

    // -------------------------------------------------------------------------
    // Async interactive remesh (CPU on worker, GPU upload time-sliced on main).
    // Pattern mirrors stream_kick_spline_cpu: parallel build_spline_meshes, then
    // main-thread apply_spline_gpu_meshes with a per-frame budget to avoid hitches.
    // preview_only and stream_upload stay fully synchronous (latency / existing path).
    // -------------------------------------------------------------------------
    struct AsyncRemeshJob {
        std::int32_t id = 0;
        std::uint64_t gen = 0;
        map::SplineInst inst{};
        std::optional<float> chain_z;
    };
    struct AsyncRemeshResult {
        std::int32_t id = 0;
        std::uint64_t gen = 0;
        std::vector<spline::SplineMesh> meshes;
        bool ok = false;
    };
    std::mutex async_remesh_mu;
    std::condition_variable async_remesh_cv;
    std::deque<AsyncRemeshJob> async_remesh_pending;
    std::deque<AsyncRemeshResult> async_remesh_ready;
    std::unordered_map<std::int32_t, std::uint64_t> async_remesh_gen; // latest gen per id
    std::unordered_set<std::int32_t> async_remesh_open; // asked for and not shown yet (main thread only)
    // Streets that could not be meshed (their .sli is missing, or gives nothing): the radius sweep and every undo asked
    // for them again, 1263 times in one test run. Not again with the same .sli and length for 10 s (the file may come back).
    struct RemeshFail {
        std::filesystem::path sli;
        float length = 0.f;
        double t = 0.0;
    };
    std::unordered_map<std::int32_t, RemeshFail> async_remesh_failed; // (main thread only)
    auto remesh_known_bad = [&](const map::SplineInst& s) {
        const auto it = async_remesh_failed.find(s.id);
        return it != async_remesh_failed.end() && it->second.sli == s.sli_path && it->second.length == static_cast<float>(s.length) &&
               glfwGetTime() - it->second.t < 10.0;
    };
    std::atomic<bool> async_remesh_stop{false};
    std::atomic<bool> async_remesh_busy{false};
    // where the view is (set by the main thread each frame): the worker meshes the nearest splines first
    std::atomic<float> async_remesh_focus_x{0.f}, async_remesh_focus_y{0.f};
    // a map's worth of streets goes over without waiting for the disk: their textures come later (pump_late_textures)
    std::atomic<bool> async_remesh_tex_later{true};
    int async_remesh_held = 0;
    std::thread async_remesh_worker;
    bool async_remesh_worker_started = false;

    auto async_remesh_ensure_worker = [&]() {
        if (async_remesh_worker_started) return;
        async_remesh_worker_started = true;
        async_remesh_stop = false;
        async_remesh_worker = std::thread([&]() {
            for (;;) {
                std::vector<AsyncRemeshJob> batch;
                {
                    std::unique_lock<std::mutex> lk(async_remesh_mu);
                    async_remesh_cv.wait(lk, [&] {
                        return async_remesh_stop.load() || !async_remesh_pending.empty();
                    });
                    if (async_remesh_stop.load() && async_remesh_pending.empty()) break;
                    // Drain all pending into one parallel batch (latest gen wins later).
                    while (!async_remesh_pending.empty()) {
                        batch.push_back(std::move(async_remesh_pending.front()));
                        async_remesh_pending.pop_front();
                    }
                }
                if (batch.empty()) continue;
                async_remesh_busy = true;
                const auto omsi_root = cfg.omsi_root;
                // Serial CPU on the dedicated remesh thread (JobSystem::parallel_for here nested with
                // main-thread pool and PSTL elsewhere -> sporadic 0xE06D7363 on first frames).
                // The nearest splines first (sorted again every 256 as the view moves), and the results handed
                // over every few splines: the boot batch is every spline of the loaded tiles (14k on Thuringer
                // Wald at 4 tiles) and went over only when all of it was done - the roads showed after minutes.
                // Their textures are read by the pool meanwhile (prefetch_textures_cpu skips what is in RAM).
                std::unordered_set<std::string> tex_sent;
                std::vector<std::filesystem::path> tex_queue;
                // (decoded here, on this thread, before the meshes that use them are handed over: queued on the
                //  pool they raced the meshes, and the main thread found them not decoded yet and read and decoded
                //  them itself while uploading the strip - a frame stall per new texture while tiles streamed in)
                auto flush_tex = [&]() {
                    if (tex_queue.empty()) return;
                    try {
                        gfx::dx12::prefetch_textures_cpu(tex_queue);
                    } catch (...) {
                    }
                    tex_queue.clear();
                };
                // (a few streets, an edit: read first as said above. Of thousands each batch waited for its textures in turn,
                //  on this one thread: 46 s more of loading card after the last object, with a slow disk)
                const bool many = batch.size() > 64;
                auto send_tex = [&]() {
                    if (!many || !async_remesh_tex_later.load(std::memory_order_relaxed)) return flush_tex();
                    for (const auto& t : tex_queue) (void)gfx::dx12::texture_in_work(t, true); // (the nearest are asked for first)
                    tex_queue.clear();
                };
                std::vector<AsyncRemeshResult> out;
                auto flush_out = [&]() {
                    if (out.empty()) return;
                    std::lock_guard<std::mutex> lk(async_remesh_mu);
                    for (auto& r : out) async_remesh_ready.push_back(std::move(r));
                    out.clear();
                };
                auto t_flush = std::chrono::steady_clock::now();
                for (std::size_t i = 0; i < batch.size(); ++i) {
                    if (i % 256 == 0 && batch.size() - i > 1) {
                        const float fx = async_remesh_focus_x.load(std::memory_order_relaxed);
                        const float fy = async_remesh_focus_y.load(std::memory_order_relaxed);
                        auto d2 = [&](const AsyncRemeshJob& j) {
                            const float dx = j.inst.position.x - fx, dy = j.inst.position.y - fy;
                            return dx * dx + dy * dy;
                        };
                        std::sort(batch.begin() + static_cast<std::ptrdiff_t>(i), batch.end(),
                                  [&](const AsyncRemeshJob& x, const AsyncRemeshJob& y) { return d2(x) < d2(y); });
                    }
                    if (async_remesh_stop.load()) break;
                    auto& job = batch[i];
                    out.emplace_back();
                    auto& r = out.back();
                    r.id = job.id;
                    r.gen = job.gen;
                    try {
                        const auto def = spline::load_sli_shared(job.inst.sli_path);
                        if (def) {
                            r.meshes = spline::build_spline_meshes(job.inst, *def, omsi_root, 0.f, job.chain_z);
                            r.ok = !r.meshes.empty();
                            for (const auto& m : r.meshes) {
                                if (m.texture_path.empty()) continue;
                                const auto t = gfx::dx12::resolve_texture_path(
                                    job.inst.sli_path, omsi::path_text(m.texture_path), omsi_root);
                                if (t && tex_sent.insert(omsi::path_text(*t)).second) tex_queue.push_back(*t);
                            }
                        } else {
                            r.ok = false;
                        }
                    } catch (const std::exception& e) {
                        r.ok = false;
                        log::error(std::string("async remesh worker id=") + std::to_string(job.id) + ": " +
                                   e.what());
                    } catch (...) {
                        r.ok = false;
                        log::error("async remesh worker id=" + std::to_string(job.id) + ": unknown exception");
                    }
                    const auto now = std::chrono::steady_clock::now();
                    if (out.size() >= 32 || now - t_flush > std::chrono::milliseconds(30)) {
                        send_tex();
                        flush_out();
                        t_flush = now;
                    }
                }
                send_tex();
                flush_out();
                async_remesh_busy = false;
            }
        });
    };

    // Undo / redo restores whole splines: results computed from the pre-undo shape must never be applied.
    auto async_remesh_invalidate_all = [&]() {
        std::lock_guard<std::mutex> lk(async_remesh_mu);
        async_remesh_pending.clear();
        async_remesh_ready.clear();
        for (auto& kv : async_remesh_gen) ++kv.second; // any in-flight job now has an older gen
    };
    auto async_remesh_backlog = [&]() -> std::size_t {
        std::lock_guard<std::mutex> lk(async_remesh_mu);
        return async_remesh_pending.size() + async_remesh_ready.size();
    };
    auto async_remesh_enqueue = [&](map::SplineInst& s) {
        async_remesh_ensure_worker();
        async_remesh_open.insert(s.id);
        std::optional<float> chain_z;
        if (s.next_id != 0) {
            for (const auto& n : edit_splines)
                if (n.id == s.next_id) {
                    chain_z = spline::spline_mesh_chain_end_z(s, n.position.z);
                    break;
                }
        }
        AsyncRemeshJob job;
        job.id = s.id;
        job.inst = s; // value copy — worker never touches edit_splines
        job.chain_z = chain_z;
        {
            std::lock_guard<std::mutex> lk(async_remesh_mu);
            job.gen = ++async_remesh_gen[s.id];
            // Drop older pending jobs for same id (latest wins).
            for (auto it = async_remesh_pending.begin(); it != async_remesh_pending.end();) {
                if (it->id == s.id) it = async_remesh_pending.erase(it);
                else ++it;
            }
            async_remesh_pending.push_back(std::move(job));
        }
        async_remesh_cv.notify_one();
    };

    // Boot: tessellate every loaded spline off the main thread; GPU upload is sliced per frame.
    {
        // (all in one go: the worker took the first one alone and read its textures before it looked at the others; and
        //  sorted them round 0,0 until the first picture)
        async_remesh_focus_x.store(camera.target_x, std::memory_order_relaxed);
        async_remesh_focus_y.store(camera.target_y, std::memory_order_relaxed);
        std::unordered_map<std::int32_t, float> z_of;
        z_of.reserve(edit_splines.size() * 2 + 1);
        for (const auto& s : edit_splines) z_of.emplace(s.id, s.position.z);
        std::deque<AsyncRemeshJob> jobs;
        for (const auto& s : edit_splines) {
            AsyncRemeshJob job;
            job.id = s.id;
            job.inst = s;
            if (s.next_id != 0)
                if (const auto it = z_of.find(s.next_id); it != z_of.end()) job.chain_z = spline::spline_mesh_chain_end_z(s, it->second);
            jobs.push_back(std::move(job));
            async_remesh_open.insert(s.id);
        }
        const std::size_t n = jobs.size();
        if (n > 0) {
            {
                std::lock_guard<std::mutex> lk(async_remesh_mu);
                for (auto& job : jobs) {
                    job.gen = ++async_remesh_gen[job.id];
                    async_remesh_pending.push_back(std::move(job));
                }
            }
            async_remesh_ensure_worker();
            async_remesh_cv.notify_one();
        }
        log::info("async remesh boot enqueue n=" + std::to_string(n) +
                  (view_only ? " [VIEW-ONLY]" : " [EDIT]"));
    }

    auto async_remesh_join = [&]() {
        if (!async_remesh_worker_started) return;
        {
            std::lock_guard<std::mutex> lk(async_remesh_mu);
            async_remesh_stop = true;
        }
        async_remesh_cv.notify_all();
        if (async_remesh_worker.joinable()) async_remesh_worker.join();
        async_remesh_worker_started = false;
        async_remesh_pending.clear();
        async_remesh_ready.clear();
        async_remesh_gen.clear();
        async_remesh_open.clear();
        async_remesh_busy = false;
        async_remesh_stop = false;
    };

    // CPU already ran on the worker. GPU apply is byte+ms budgeted (no fixed spline count).
    auto pump_async_remesh = [&]() {
        {
            float fx = 0.f, fy = 0.f, fz = 0.f;
            camera.eye_position(fx, fy, fz);
            async_remesh_focus_x.store(fx, std::memory_order_relaxed);
            async_remesh_focus_y.store(fy, std::memory_order_relaxed);
        }
        // Before the first picture nothing takes late textures in yet, and each would be read here and now. If it stays so
        // (FEDITOR_TEX_SYNC), the worker reads them as before.
        const bool later = renderer.textures_come_later();
        async_remesh_held = later ? 0 : (std::min)(async_remesh_held + 1, 31);
        async_remesh_tex_later.store(async_remesh_held <= 30, std::memory_order_relaxed);
        if (!later && async_remesh_held <= 30) return;
        auto& gov = omsi::LoadGovernor::global();
        auto fb = gov.budget();
        int done = 0;
        std::uint64_t bytes = 0;
        for (;;) {
            AsyncRemeshResult r;
            {
                std::lock_guard<std::mutex> lk(async_remesh_mu);
                if (async_remesh_ready.empty()) break;
                r = std::move(async_remesh_ready.front());
                async_remesh_ready.pop_front();
            }
            {
                std::lock_guard<std::mutex> lk(async_remesh_mu);
                const auto it = async_remesh_gen.find(r.id);
                if (it != async_remesh_gen.end() && r.gen != it->second) continue;
            }
            async_remesh_open.erase(r.id);
            if (!r.ok) {
                for (const auto& s : edit_splines) {
                    if (s.id != r.id) continue;
                    auto& f = async_remesh_failed[r.id];
                    if (f.sli != s.sli_path) // (said once for each .sli, not at every retry)
                        log::warn("async remesh failed id=" + std::to_string(r.id) + " " + omsi::path_utf8(s.sli_path.filename()));
                    f = {s.sli_path, static_cast<float>(s.length), glfwGetTime()};
                    break;
                }
                continue;
            }
            async_remesh_failed.erase(r.id);
            map::SplineInst* sp = nullptr;
            for (auto& s : edit_splines) {
                if (s.id == r.id) {
                    sp = &s;
                    break;
                }
            }
            if (!sp) continue;
            if (!spline_meshes_sane(r.meshes)) {
                log::warn("async remesh: dropped inconsistent result id=" + std::to_string(r.id));
                continue;
            }
            std::uint64_t add = 0;
            std::uint64_t nv = 0, ni = 0;
            for (const auto& m : r.meshes) {
                add += m.vertices.size() * sizeof(m.vertices[0]);
                add += m.indices.size() * sizeof(m.indices[0]);
                nv += m.vertices.size();
                ni += m.indices.size();
            }
            auto c = omsi::FrameBudget::gpu_mesh(nv, ni);
            c.bytes = add;
            if (gov.admit(fb, omsi::LoadGovernor::Kind::Spline, c) == omsi::FrameBudget::Admit::Defer) {
                std::lock_guard<std::mutex> lk(async_remesh_mu);
                async_remesh_open.insert(r.id);
                async_remesh_ready.push_front(std::move(r));
                break;
            }
            const auto t0 = std::chrono::steady_clock::now();
            apply_spline_gpu_meshes(*sp, r.meshes, false, true);
            // Unconditional WF off after async commit (preview remesh may have left strips wire).
            if (auto* gpu = find_spline_gpu(sp->id)) {
                for (auto c : gpu->chunks)
                    if (c < renderer.chunk_count()) renderer.set_chunk_wireframe(c, false);
            }
            const double dt =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            fb.charge(dt, c);
            gov.learn(omsi::LoadGovernor::Kind::Spline, c.bytes, dt);
            bytes += add;
            ++done;
            if (fb.expired() || !fb.time_ok()) break;
        }
        if (done > 0) {
            static auto s_remesh_log = std::chrono::steady_clock::now();
            const auto now = std::chrono::steady_clock::now();
            if (now - s_remesh_log > std::chrono::seconds(1)) {
                s_remesh_log = now;
                log::info("async remesh GPU +" + std::to_string(done) + " bytes=" + std::to_string(bytes));
            }
        }
    };

    // Splines an edit showed as a wireframe preview keep that preview until "Colocar" (button / Enter /
    // another selection): the full remesh at the end of each drag turned them into white untextured
    // strips while their textures were still loading.
    std::unordered_set<std::int32_t> spline_preview_ids;
    std::unordered_set<std::int32_t> spline_pending_place;
    bool spline_place_committing = false;
    double spline_last_preview_t = 0.0; // last wireframe preview (auto place waits until edits go quiet)
    // live drag (G / R / RR / nodes): the synchronous preview remeshes get ~5 ms a frame (at least 2 of them);
    // the rest of a long chain catches up on the next frames instead of freezing the mouse (each is a full
    // mesh build + upload on the main thread - a wide 6-lane .sli chain cost 20-100 ms a frame)
    double preview_remesh_ms = 0.0;
    int preview_remesh_n = 0;
    std::unordered_set<std::int32_t> preview_remesh_deferred;
    auto remesh_spline_one = [&](map::SplineInst& s, bool preview_only, bool stream_upload) -> bool {
        // Interactive full remesh: CPU off main thread. Preview + stream stay sync.
        if (!preview_only) preview_remesh_deferred.erase(s.id);
        if (!preview_only && !stream_upload) {
            if (!spline_place_committing && spline_preview_ids.count(s.id)) {
                spline_pending_place.insert(s.id);
                return true; // the wireframe preview stays until placed
            }
            spline_preview_ids.erase(s.id);
            spline_pending_place.erase(s.id);
            async_remesh_enqueue(s);
            return true;
        }
        if (preview_only && !stream_upload) {
            spline_preview_ids.insert(s.id);
            spline_last_preview_t = glfwGetTime();
        }
        if (preview_only && !stream_upload && preview_remesh_n >= 2 && preview_remesh_ms > 5.0) {
            preview_remesh_deferred.insert(s.id);
            return true;
        }
        preview_remesh_deferred.erase(s.id);
        const auto prm_t0 = std::chrono::steady_clock::now();
        struct PrmAcc {
            double& ms; int& n; bool on; std::chrono::steady_clock::time_point t0;
            ~PrmAcc() {
                if (!on) return;
                ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                ++n;
            }
        } prm_acc{preview_remesh_ms, preview_remesh_n, preview_only && !stream_upload, prm_t0};
        if (stream_upload) {
            spline_preview_ids.erase(s.id);
            spline_pending_place.erase(s.id);
        }
        const auto def = spline::load_sli_shared(s.sli_path);
        if (!def) {
            log::warn("remesh spline missing sli id=" + std::to_string(s.id));
            if (!s.sli_path.empty()) {
                const auto mid = spline::evaluate_spline(s, s.length * 0.5f);
                mark_missing_asset(true, s.id, mid.x, mid.y, mid.z, omsi::path_utf8(s.sli_path.filename()));
            }
            return false;
        }
        std::optional<float> chain_z;
        if (s.next_id != 0) {
            for (const auto& n : edit_splines)
                if (n.id == s.next_id) {
                    chain_z = spline::spline_mesh_chain_end_z(s, n.position.z);
                    break;
                }
        }
        const auto meshes = spline::build_spline_meshes(s, *def, cfg.omsi_root, 0.f, chain_z);
        if (meshes.empty()) {
            log::warn("remesh spline empty id=" + std::to_string(s.id));
            return false;
        }
        return apply_spline_gpu_meshes(s, meshes, preview_only, stream_upload);
    };
    auto remesh_spline = [&](map::SplineInst& s, bool preview_only = false, bool stream_upload = false) -> bool {
        const bool ok = remesh_spline_one(s, preview_only, stream_upload);
        // Pegar cadena: follow ONLY already-linked next_id successors (same .sli).
        // Never proximity-scan for new links while dragging — that was "detecting"
        // unrelated nearby splines in real time. Visual update runs in preview_only
        // so the chain moves with the primary while G/R/etc is held.
        if (!ok) return ok;
        if (spline_chain_follow_guard != 0) return ok;
        if (!panel.imgui_state().spline_stick_chain) return ok;
        ++spline_chain_follow_guard;
        std::unordered_set<std::int32_t> seen;
        std::int32_t sid = s.id;
        int hops = 0;
        for (int hop = 0; hop < 256; ++hop) {
            map::SplineInst* cur = nullptr;
            for (auto& x : edit_splines) {
                if (x.id == sid) {
                    cur = &x;
                    break;
                }
            }
            if (!cur || !seen.insert(cur->id).second) break;
            if (cur->next_id == 0 || seen.count(cur->next_id)) break;
            map::SplineInst* nxt = nullptr;
            for (auto& x : edit_splines) {
                if (x.id == cur->next_id) {
                    nxt = &x;
                    break;
                }
            }
            if (!nxt) {
                log::info("[spline_chain] break at id=" + std::to_string(cur->id) +
                          " next_id=" + std::to_string(cur->next_id) + " (missing)");
                break; // broken link or different .sli — stop, do NOT search nearby
            }
            const auto e = spline::evaluate_spline(*cur, cur->length);
            // Pegar/unir cadena (stick): siempre pega el start de next al end de cur.
            // - SIN fill_chain: NO fijar el final de next. Solo mueve start+heading y
            //   conserva L/R propios → la cadena sigue al spline editado (G/R/RR/etc).
            // - CON fill_chain: re-fit para preservar el END pose viejo (biarc-style).
            const bool do_fill = panel.imgui_state().spline_fill_chain;
            float old_ex = 0.f, old_ey = 0.f, old_ez = 0.f, old_eh = 0.f;
            if (do_fill) {
                const auto old_end = spline::evaluate_spline(*nxt, nxt->length);
                old_ex = old_end.x;
                old_ey = old_end.y;
                old_ez = old_end.z;
                old_eh = old_end.heading_rad * (180.f / 3.14159265f);
            }
            nxt->position.x = e.x;
            nxt->position.y = e.y;
            nxt->position.z = e.z;
            spline::apply_child_joint_from_parent(*nxt, *cur);
            if (do_fill) {
                float len = nxt->length, rad = nxt->radius;
                if (spline::fit_spline_to_end_heading(nxt->position.x, nxt->position.y, nxt->heading_deg,
                                                      old_ex, old_ey, old_eh, len, rad) &&
                    len >= 0.25f && std::isfinite(len) && std::isfinite(rad)) {
                    nxt->length = len;
                    nxt->radius = rad;
                } else {
                    spline::fit_spline_to_xy(nxt->position.x, nxt->position.y, nxt->heading_deg,
                                             old_ex, old_ey, len, rad);
                    if (len < 0.25f) len = 0.25f;
                    nxt->length = len;
                    nxt->radius = rad;
                }
                (void)old_ez;
            }
            // Keep existing prev/next; do not rewire or invent links.
            // L/R sin fill se dejan intactos → cadena se arrastra libre.
            remesh_spline_one(*nxt, preview_only, stream_upload);
            ++hops;
            sid = nxt->id;
        }
        if (hops > 0 && !preview_only)
            log::info("[spline_chain] followed " + std::to_string(hops) +
                      " hop(s) from id=" + std::to_string(s.id));
        --spline_chain_follow_guard;
        return ok;
    };
    auto commit_spline_place = [&]() {
        if (spline_pending_place.empty() && spline_preview_ids.empty()) return;
        std::unordered_set<std::int32_t> ids = spline_pending_place;
        ids.insert(spline_preview_ids.begin(), spline_preview_ids.end());
        spline_place_committing = true;
        for (auto& sp : edit_splines)
            if (ids.count(sp.id)) remesh_spline(sp, false);
        spline_place_committing = false;
        spline_pending_place.clear();
        spline_preview_ids.clear();
        log::info("spline place commit n=" + std::to_string(ids.size()));
    };
    auto sync_prev_skew_from_child = [&](map::SplineInst& child) {
        if (child.prev_id == 0) return;
        for (auto& p : edit_splines) {
            if (p.id != child.prev_id) continue;
            spline::apply_parent_skew_from_child_heading(p, child);
            break;
        }
    };
    auto clear_spline_wireframe = [&](const map::SplineInst& sp) {
        if (spline_pending_place.count(sp.id) || spline_preview_ids.count(sp.id)) return; // until "Colocar"
        if (auto* gpu = find_spline_gpu(sp.id)) {
            for (const auto c : gpu->chunks) {
                if (c < renderer.chunk_count()) renderer.set_chunk_wireframe(c, false);
            }
        }
    };
    // OMSI TFileSpline.RefreshNachfolger: rewrite next pose from parent end + joint.
    // Side-effect remeshes never stay in wireframe (only actively moved ids may).
    auto refresh_nachfolger = [&](map::SplineInst& parent, bool preview_only = false) {
        std::unordered_set<std::int32_t> seen;
        map::SplineInst* cur = &parent;
        for (int hop = 0; hop < 256; ++hop) {
            if (!seen.insert(cur->id).second) break;
            if (cur->next_id == 0) break;
            map::SplineInst* nxt = nullptr;
            for (auto& x : edit_splines) {
                if (x.id == cur->next_id) {
                    nxt = &x;
                    break;
                }
            }
            if (!nxt) break;
            const auto e = spline::evaluate_spline(*cur, cur->length);
            nxt->position.x = e.x;
            nxt->position.y = e.y;
            nxt->position.z = e.z;
            spline::apply_child_joint_from_parent(*nxt, *cur);
            remesh_spline_one(*nxt, preview_only, false);
            clear_spline_wireframe(*nxt);
            cur = nxt;
        }
    };
    // After rotating `moved` ids: incoming joint from unselected prev (Ctrl → skew_end=0).
    auto after_rotate_spline_ids = [&](const std::unordered_set<std::int32_t>& moved, bool preview_only,
                                       bool ctrl_straight) {
        if (moved.empty()) return;
        std::unordered_set<std::int32_t> done_refresh;
        for (auto& s : edit_splines) {
            if (!moved.count(s.id)) continue;
            if (s.prev_id != 0 && !moved.count(s.prev_id)) {
                for (auto& p : edit_splines) {
                    if (p.id != s.prev_id) continue;
                    if (ctrl_straight) {
                        p.skew_end = 0.f;
                        s.skew_start = 0.f;
                    } else {
                        spline::apply_parent_skew_from_child_heading(p, s);
                    }
                    // Parent is a side-effect: remesh then always clear WF.
                    remesh_spline_one(p, preview_only, false);
                    clear_spline_wireframe(p);
                    if (done_refresh.insert(p.id).second) refresh_nachfolger(p, preview_only);
                    break;
                }
            }
            remesh_spline_one(s, preview_only, false);
            clear_spline_wireframe(s);
            if (done_refresh.insert(s.id).second) refresh_nachfolger(s, preview_only);
        }
        // Commit / any leftover: force WF off on whole moved set + neighbors.
        for (auto& s : edit_splines) {
            if (!moved.count(s.id) && !moved.count(s.prev_id) && !moved.count(s.next_id)) continue;
            clear_spline_wireframe(s);
        }
    };
    auto unlink_spline_chain_ids = [&](std::int32_t sid) {
        if (sid == 0) return;
        for (auto& s : edit_splines) {
            if (s.id == sid) {
                s.prev_id = 0;
                s.next_id = 0;
            } else {
                if (s.next_id == sid) s.next_id = 0;
                if (s.prev_id == sid) s.prev_id = 0;
            }
        }
    };
    auto maybe_unlink_on_free_move = [&](std::int32_t sid) {
        if (panel.imgui_state().spline_stick_chain) return;
        unlink_spline_chain_ids(sid);
    };
    // In a co-op room every editor allocates new ids in its own range (host: < 100M, guest k: 100M + k*10M),
    // so two people placing objects at the same time never create the same id. Outside a room: max + 1.
    // (streets and objects count together, as in OMSI; one given is not given again, not even after an undo)
    auto next_map_id = [&]() -> std::int32_t {
        std::int32_t lo = 1, hi = 0x7fffffff;
        omsi::coop::Session::get().id_range(lo, hi);
        std::int32_t m = lo - 1;
        if (id_floor > lo && id_floor <= hi) m = id_floor - 1;
        const auto see = [&](std::int32_t id) {
            if (id >= lo && id <= hi) m = (std::max)(m, id);
        };
        for (const auto& s : edit_splines) see(s.id);
        for (const auto& s : transient_splines) see(s.id);
        for (const auto& o : edit_objects) see(o.id);
        for (const auto& o : transient_objects) see(o.id);
        for (const auto& e : edit_spline_attachments) see(e.att.instance_id);
        if (lo == 1 && m < hi - 1) id_floor = m + 2; // (not a guest's range: that is not the map's count)
        return m + 1;
    };
    auto next_spline_id = [&]() -> std::int32_t { return next_map_id(); };
    auto next_object_id = [&]() -> std::int32_t { return next_map_id(); };

    auto tile_size_at = [&](std::int32_t gx, std::int32_t gy) -> float {
        float size_m = map::kStandardTileMeters;
        if (const auto* m = world.tile_layout().find_grid(gx, gy)) size_m = m->size_meters;
        return size_m;
    };
    auto find_tile_mut_xy = [&](float ex, float ey) -> map::MapTileData* {
        map::MapTileData* best = nullptr;
        float best_d2 = 1.e30f;
        for (auto& tile : world.tiles_mut()) {
            const auto [rx, ry] = tile_rel(tile.grid_x, tile.grid_y);
            const float size_m = tile_size_at(tile.grid_x, tile.grid_y);
            const float lx = ex - rx;
            const float ly = ey - ry;
            if (lx >= -0.5f && ly >= -0.5f && lx <= size_m + 0.5f && ly <= size_m + 0.5f) return &tile;
            const float cx = rx + size_m * 0.5f;
            const float cy = ry + size_m * 0.5f;
            const float dx = ex - cx;
            const float dy = ey - cy;
            const float d2 = dx * dx + dy * dy;
            if (d2 < best_d2) {
                best_d2 = d2;
                best = &tile;
            }
        }
        return best;
    };
    // "Conjunto de spline": while part 0 of a set stands for the whole set (selected, mode on) the .map keeps the
    // real part 0, kept here by id (mod_spline_sets)
    std::unordered_map<std::int32_t, map::SplineInst> spline_set_stash;
    // Which .map each object / street goes into: exactly one. Maps lean things over a tile's edge, also where there is no
    // tile beside it; "what lies in the tile, 1 m around it included" lost those on the first save and wrote what was
    // near an edge into both tiles. What came in a tile near or past its edge stays in it while it is not moved
    // (remembered, so an undo after a save puts it back there); anything else goes where it stands, or into the nearest.
    struct EdgeHome {
        std::int32_t gx, gy;
        float lx, ly;
    };
    std::unordered_map<std::int32_t, std::vector<EdgeHome>> edge_home_obj, edge_home_spl;
    std::unordered_set<std::int64_t> edge_noted; // tiles looked at since they came in
    // Whose tile went out of memory with them still on screen (a street that reaches into a tile that stays, what was
    // edited): it is that tile's file they are in and stay in, wherever they are moved, until it is back.
    using TileAt = std::pair<std::int32_t, std::int32_t>;
    std::unordered_map<std::int32_t, TileAt> away_home_obj, away_home_spl;
    struct AwayPosts { // of a street deleted there: its place in the file, what stood along it, who was linked to it
        TileAt tile;
        std::size_t at = 0;
        std::vector<map::MapSplineAttachmentInst> v;
        std::vector<std::int32_t> before, after;
    };
    std::unordered_map<std::int32_t, AwayPosts> away_posts;
    auto note_tiles_leaving = [&](const std::unordered_set<std::int64_t>& leaving) {
        const auto one = [&](auto& away, auto list) {
            std::erase_if(away, [&](const auto& e) { return leaving.count(tile_key(e.second.first, e.second.second)) != 0; });
            for (const auto& t : world.tiles())
                if (leaving.count(tile_key(t.grid_x, t.grid_y)))
                    for (const auto& x : list(t)) away[x.id] = {t.grid_x, t.grid_y};
            for (const auto& t : world.tiles())
                if (!leaving.count(tile_key(t.grid_x, t.grid_y)))
                    for (const auto& x : list(t)) away.erase(x.id);
        };
        one(away_home_obj, [](const map::MapTileData& t) -> const auto& { return t.objects; });
        one(away_home_spl, [](const map::MapTileData& t) -> const auto& { return t.splines; });
    };
    auto note_edge_homes = [&](bool only_new = false) {
        for (const auto& tile : world.tiles()) {
            if (!edge_noted.insert(tile_key(tile.grid_x, tile.grid_y)).second && only_new) continue;
            const float size_m = tile_size_at(tile.grid_x, tile.grid_y);
            const auto note = [&](auto& homes, std::int32_t id, float lx, float ly) {
                constexpr float in = 0.1f;
                if (lx > in && ly > in && lx < size_m - in && ly < size_m - in) return;
                auto& v = homes[id];
                for (const auto& h : v)
                    if (h.gx == tile.grid_x && h.gy == tile.grid_y && std::fabs(h.lx - lx) < 0.02f && std::fabs(h.ly - ly) < 0.02f) return;
                v.push_back({tile.grid_x, tile.grid_y, lx, ly});
            };
            for (const auto& o : tile.objects) note(edge_home_obj, o.id, o.position.x, o.position.y);
            for (const auto& s : tile.splines) note(edge_home_spl, s.id, s.position.x, s.position.y);
        }
    };
    struct TileSpot {
        std::int32_t gx, gy;
        float x, y, size;
    };
    auto tile_spots = [&]() {
        std::vector<TileSpot> v;
        for (const auto& tile : world.tiles()) {
            const auto [x, y] = tile_rel(tile.grid_x, tile.grid_y);
            v.push_back({tile.grid_x, tile.grid_y, x, y, tile_size_at(tile.grid_x, tile.grid_y)});
        }
        return v;
    };
    // (a tile that went out of memory still has in its file what leaned over its edge: that is nobody else's to write)
    auto file_tile_of = [&](const std::vector<TileSpot>& spots, const std::unordered_map<std::int32_t, std::vector<EdgeHome>>& homes,
                           std::int32_t id, float x, float y) -> std::pair<std::int32_t, std::int32_t> {
        const auto& away = &homes == &edge_home_obj ? away_home_obj : away_home_spl;
        if (const auto a = away.find(id); a != away.end() &&
                                          std::none_of(spots.begin(), spots.end(), [&](const TileSpot& t) { return TileAt{t.gx, t.gy} == a->second; }))
            return a->second;
        if (const auto it = homes.find(id); it != homes.end())
            for (const auto& h : it->second) {
                const auto [hx, hy] = tile_rel(h.gx, h.gy);
                if (std::fabs(x - hx - h.lx) < 0.05f && std::fabs(y - hy - h.ly) < 0.05f) return {h.gx, h.gy};
            }
        const TileSpot* best = nullptr;
        float best_d = 1e30f;
        for (const auto& t : spots) {
            const float lx = x - t.x, ly = y - t.y;
            if (lx >= 0.f && ly >= 0.f && lx < t.size && ly < t.size) return {t.gx, t.gy};
            const float d = std::hypot((std::max)({0.f, -lx, lx - t.size}), (std::max)({0.f, -ly, ly - t.size}));
            if (d < best_d) best_d = d, best = &t;
        }
        return best ? std::pair{best->gx, best->gy} : std::pair<std::int32_t, std::int32_t>{0, 0};
    };
    auto sync_tile_lists_only = [&](map::MapTileData& tile) {
        note_edge_homes(); // (before the lists are made anew)
        const auto spots = tile_spots();
        const std::pair<std::int32_t, std::int32_t> here{tile.grid_x, tile.grid_y};
        const map::MapTileData before_sync = tile;
        const auto [rx, ry] = tile_rel(tile.grid_x, tile.grid_y);
        tile.objects.clear();
        tile.splines.clear();
        std::unordered_set<std::int32_t> attach_child_ids;
        for (const auto& a : edit_attachments) attach_child_ids.insert(a.child_id);
        for (const auto& o : edit_objects) {
            if (spline_attach_spawn_ids.count(o.id)) continue;
            if (attach_child_ids.count(o.id)) continue;
            // an unsaved junction preview (Cruce tab) is only on screen: it never goes into a .map
            if (o.sco_path.native().find(L"_junction_preview") != std::wstring::npos) continue;
            if (file_tile_of(spots, edge_home_obj, o.id, o.position.x, o.position.y) != here) continue;
            const float lx = o.position.x - rx;
            const float ly = o.position.y - ry;
            auto c = o;
            c.position.x = lx;
            c.position.y = ly;
            tile.objects.push_back(std::move(c));
        }
        for (const auto& s0 : edit_splines) {
            const map::SplineInst* sp_src = &s0;
            if (s0.set_collapsed) {
                if (const auto st_it = spline_set_stash.find(s0.id); st_it != spline_set_stash.end()) sp_src = &st_it->second;
            }
            const auto& s = *sp_src;
            if (file_tile_of(spots, edge_home_spl, s.id, s.position.x, s.position.y) != here) continue;
            const float lx = s.position.x - rx;
            const float ly = s.position.y - ry;
            auto c = s;
            c.set_collapsed = false;
            c.position.x = lx;
            c.position.y = ly;
            tile.splines.push_back(std::move(c));
        }
        tile.attachments.clear();
        for (const auto& a : edit_attachments) {
            bool on_tile = false;
            std::int32_t walk = a.parent_id;
            for (int guard = 0; guard < 64 && !on_tile; ++guard) {
                for (const auto& o : tile.objects) {
                    if (o.id == walk) {
                        on_tile = true;
                        break;
                    }
                }
                if (on_tile) break;
                bool found = false;
                for (const auto& b : edit_attachments) {
                    if (b.child_id != walk) continue;
                    walk = b.parent_id;
                    found = true;
                    break;
                }
                if (!found) break;
            }
            if (on_tile) tile.attachments.push_back(a);
        }
        tile.spline_attachments.clear();
        for (const auto& entry : edit_spline_attachments) {
            if (entry.tile_gx != tile.grid_x || entry.tile_gy != tile.grid_y) continue;
            if (editor_deleted_object_ids.count(entry.att.instance_id)) continue;
            if (entry.parent_spline_id > 0 && editor_deleted_spline_ids.count(entry.parent_spline_id))
                continue;
            auto att = entry.att;
            if (entry.parent_spline_id > 0) {
                int found = -1;
                for (std::size_t si = 0; si < tile.splines.size(); ++si) {
                    if (tile.splines[si].id == entry.parent_spline_id) {
                        found = static_cast<int>(si);
                        break;
                    }
                }
                if (found < 0) continue;
                att.spline_index = found;
            }
            tile.spline_attachments.push_back(std::move(att));
        }
        map::remap_objects_from_file_order(tile, before_sync);
    };
    // Changed things whose own tile is out of memory: that tile's file is read, given what is on screen of it (moved, changed,
    // brought back by an undo) and what was deleted, and written with the rest.
    std::vector<std::unique_ptr<map::MapTileData>> away_save;
    const auto away_near = [](auto& v, const auto was, float tol) {
        if (std::fabs(v - was) <= tol) v = was; // (what the text of the file rounds is no change)
    };
    const auto away_same_spl = [&](map::SplineInst& c, const map::SplineInst& was) {
        away_near(c.position.x, was.position.x, 0.003f), away_near(c.position.y, was.position.y, 0.003f), away_near(c.position.z, was.position.z, 0.001f);
        c.position.w = was.position.w;
        away_near(c.heading_deg, was.heading_deg, 1e-4f), away_near(c.length, was.length, 1e-3f);
        away_near(c.radius, was.radius, (std::max)(1e-3f, std::fabs(static_cast<float>(was.radius)) * 1e-6f));
        away_near(c.start_grad, was.start_grad, 1e-4f), away_near(c.end_grad, was.end_grad, 1e-4f), away_near(c.delta_height, was.delta_height, 1e-3f);
        away_near(c.cant_start, was.cant_start, 1e-4f), away_near(c.cant_end, was.cant_end, 1e-4f);
        away_near(c.skew_start, was.skew_start, 1e-4f), away_near(c.skew_end, was.skew_end, 1e-4f);
        away_near(c.local_length, was.local_length, 1e-3f);
        c.length_accum = was.length_accum; // (not in the file: worked out from the chain, which goes on in other tiles - the file was written at each save)
        away_near(c.set_dx, was.set_dx, 1e-3f), away_near(c.set_dy, was.set_dy, 1e-3f), away_near(c.set_dz, was.set_dz, 1e-3f);
        away_near(c.set_heading, was.set_heading, 1e-4f), away_near(c.set_length, was.set_length, 1e-3f), away_near(c.set_radius, was.set_radius, 1e-3f);
        away_near(c.set_clearance, was.set_clearance, 1e-4f);
        c.set_sig = was.set_sig;
        c.set_collapsed = was.set_collapsed;
        return undo_detail::SplEq{}(c, was);
    };
    const auto away_same_obj = [&](map::MapObjectInst& c, const map::MapObjectInst& was) {
        away_near(c.position.x, was.position.x, 0.003f), away_near(c.position.y, was.position.y, 0.003f), away_near(c.position.z, was.position.z, 0.001f);
        c.position.w = was.position.w;
        away_near(c.rotation_deg.x, was.rotation_deg.x, 1e-4f), away_near(c.rotation_deg.y, was.rotation_deg.y, 1e-4f), away_near(c.rotation_deg.z, was.rotation_deg.z, 1e-4f);
        c.rotation_deg.w = was.rotation_deg.w;
        away_near(c.tree_height, was.tree_height, 1e-3f), away_near(c.tree_aspect, was.tree_aspect, 1e-3f);
        return undo_detail::ObjEq{}(c, was);
    };
    // the item as its tile's file has it (metres of that tile; of a set shown as one, its real part)
    const auto away_local = [&](const auto& x, const TileAt& at) {
        auto c = x;
        if constexpr (std::is_same_v<std::decay_t<decltype(x)>, map::SplineInst>) {
            if (x.set_collapsed)
                if (const auto it = spline_set_stash.find(x.id); it != spline_set_stash.end()) c = it->second;
            c.set_collapsed = false;
        }
        const auto [rx, ry] = tile_rel(at.first, at.second);
        c.position.x -= rx;
        c.position.y -= ry;
        return c;
    };
    auto collect_away_tiles = [&]() {
        away_save.clear();
        if (away_home_obj.empty() && away_home_spl.empty()) return;
        std::set<TileAt> loaded;
        for (const auto& t : world.tiles()) loaded.insert({t.grid_x, t.grid_y});
        struct Of {
            std::vector<const map::SplineInst*> spl;
            std::vector<const map::MapObjectInst*> obj;
            std::vector<std::int32_t> no_spl, no_obj;
        };
        std::map<TileAt, Of> of;
        const auto at = [&](const auto& away, std::int32_t id) -> Of* {
            const auto it = away.find(id);
            return it == away.end() || loaded.count(it->second) ? nullptr : &of[it->second];
        };
        std::unordered_set<std::int32_t> child;
        for (const auto& a : edit_attachments) child.insert(a.child_id);
        for (const auto& s : edit_splines)
            if (auto* o = at(away_home_spl, s.id)) o->spl.push_back(&s);
        for (const auto& x : edit_objects) {
            if (spline_attach_spawn_ids.count(x.id) || child.count(x.id)) continue;
            if (auto* o = at(away_home_obj, x.id)) o->obj.push_back(&x);
        }
        for (const auto id : editor_deleted_spline_ids)
            if (auto* o = at(away_home_spl, id)) o->no_spl.push_back(id);
        for (const auto id : editor_deleted_object_ids)
            if (auto* o = at(away_home_obj, id)) o->no_obj.push_back(id);
        for (const auto& [tile_at, o] : of) {
            const map::MapTileRef* ref = nullptr;
            for (const auto& g : cfg.global.tiles)
                if (g.grid_x == tile_at.first && g.grid_y == tile_at.second) ref = &g;
            if (!ref) continue;
            auto read = map::load_map_tile(map::workspace_tile_map_for_read(cfg.workspace ? &*cfg.workspace : nullptr, ref->tile_path), cfg.omsi_root);
            if (!read) {
                log::warn("away tile not read: " + omsi::path_utf8(ref->tile_path));
                continue;
            }
            auto& t = *read;
            t.path = ref->tile_path;
            t.grid_x = ref->grid_x;
            t.grid_y = ref->grid_y;
            map::fit_tile_to_grid(t, cfg.global);
            const map::MapTileData was = t;
            bool changed = false;
            const auto find = [](const auto& v, std::int32_t id) {
                return static_cast<std::size_t>(std::find_if(v.begin(), v.end(), [&](const auto& x) { return x.id == id; }) - v.begin());
            };
            for (const auto id : o.no_spl) {
                const auto i = find(t.splines, id);
                if (i >= t.splines.size()) continue;
                AwayPosts cut{tile_at, i, {}, {}, {}};
                const auto n = static_cast<std::int32_t>(t.splines.size()), k = static_cast<std::int32_t>(i);
                std::vector<map::MapSplineAttachmentInst> rest;
                for (auto& a : t.spline_attachments) {
                    if (a.spline_index == k) {
                        cut.v.push_back(a);
                        continue;
                    }
                    if (a.spline_index > k && a.spline_index < n) --a.spline_index;
                    rest.push_back(a);
                }
                t.spline_attachments = std::move(rest);
                t.splines.erase(t.splines.begin() + static_cast<std::ptrdiff_t>(i));
                for (auto& s : t.splines) {
                    if (s.next_id == id) cut.before.push_back(s.id), s.next_id = 0;
                    if (s.prev_id == id) cut.after.push_back(s.id), s.prev_id = 0;
                }
                away_posts[id] = std::move(cut);
                changed = true;
            }
            for (const auto* s : o.spl) {
                auto c = away_local(*s, tile_at);
                auto i = find(t.splines, c.id);
                if (i < t.splines.size()) {
                    if (away_same_spl(c, t.splines[i])) continue;
                    t.splines[i] = std::move(c);
                    changed = true;
                    continue;
                }
                // (deleted, saved and undone: back where it was, with what stood along it)
                const auto cut = away_posts.find(c.id);
                const bool had = cut != away_posts.end() && cut->second.tile == tile_at;
                if (had) i = (std::min)(cut->second.at, t.splines.size());
                const auto n = static_cast<std::int32_t>(t.splines.size()), k = static_cast<std::int32_t>(i);
                for (auto& a : t.spline_attachments)
                    if (a.spline_index >= k && a.spline_index < n) ++a.spline_index;
                if (had) {
                    for (auto a : cut->second.v) a.spline_index = k, t.spline_attachments.push_back(std::move(a));
                    for (auto& q : t.splines) {
                        const auto in = [&](const auto& v) { return std::find(v.begin(), v.end(), q.id) != v.end(); };
                        if (q.next_id == 0 && in(cut->second.before)) q.next_id = c.id;
                        if (q.prev_id == 0 && in(cut->second.after)) q.prev_id = c.id;
                    }
                }
                t.splines.insert(t.splines.begin() + static_cast<std::ptrdiff_t>(i), std::move(c));
                changed = true;
            }
            for (const auto id : o.no_obj) {
                const auto i = find(t.objects, id);
                if (i >= t.objects.size()) continue;
                t.objects.erase(t.objects.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
            }
            for (const auto* x : o.obj) {
                auto c = away_local(*x, tile_at);
                const auto i = find(t.objects, c.id);
                if (i < t.objects.size() && away_same_obj(c, t.objects[i])) continue;
                if (i < t.objects.size()) t.objects[i] = std::move(c);
                else t.objects.push_back(std::move(c));
                changed = true;
            }
            { // what hangs on them, as it hangs now
                std::unordered_set<std::int32_t> root(o.no_obj.begin(), o.no_obj.end());
                for (const auto* x : o.obj) root.insert(x->id);
                const auto hung = [&](const auto& all) {
                    std::vector<map::MapAttachObjectInst> v;
                    auto up = root;
                    std::vector<char> in(all.size(), 0);
                    for (bool more = true; more;) {
                        more = false;
                        for (std::size_t i = 0; i < all.size(); ++i)
                            if (!in[i] && up.count(all[i].parent_id)) in[i] = 1, up.insert(all[i].child_id), more = true;
                    }
                    for (std::size_t i = 0; i < all.size(); ++i)
                        if (in[i]) v.push_back(all[i]);
                    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.child_id < b.child_id; });
                    return v;
                };
                const auto file = hung(t.attachments), now = hung(edit_attachments);
                const auto same = [](const map::MapAttachObjectInst& a, const map::MapAttachObjectInst& b) {
                    const auto near_ = [](float x, float y) { return std::fabs(x - y) <= 1e-4f; };
                    return a.child_id == b.child_id && a.parent_id == b.parent_id && a.sco_path == b.sco_path && a.attach_point_index == b.attach_point_index &&
                           near_(a.extra_rot_y, b.extra_rot_y) && near_(a.extra_rot_x, b.extra_rot_x) && near_(a.extra_rot_y2, b.extra_rot_y2) &&
                           near_(a.extra_rot_z, b.extra_rot_z) && a.options_flag == b.options_flag && a.label == b.label &&
                           a.object_text_lines == b.object_text_lines && a.varparent_id == b.varparent_id && a.align_terrain == b.align_terrain;
                };
                if (!std::equal(file.begin(), file.end(), now.begin(), now.end(), same)) {
                    std::unordered_set<std::int32_t> out;
                    for (const auto& a : file) out.insert(a.child_id);
                    std::erase_if(t.attachments, [&](const auto& a) { return out.count(a.child_id) != 0; });
                    t.attachments.insert(t.attachments.end(), now.begin(), now.end());
                    changed = true;
                }
            }
            if (!changed) continue;
            map::remap_objects_from_file_order(t, was);
            log::info("away tile to write (" + std::to_string(tile_at.first) + "," + std::to_string(tile_at.second) + ")");
            away_save.push_back(std::make_unique<map::MapTileData>(std::move(t)));
        }
    };
    const auto is_away_save = [&](const map::MapTileData& t) {
        return std::any_of(away_save.begin(), away_save.end(), [&](const auto& p) { return p.get() == &t; });
    };
    auto sync_and_write_tile = [&](map::MapTileData& tile) {
        if (view_only) {
            log::info("skip tile write (VIEW-ONLY) " + omsi::path_utf8(tile.path.filename()));
            return;
        }
        // an automatic test run (OMSI_TEST_*) never writes the map: the exit flush of one rewrote the user's
        // working tiles (and their street names' encoding with them)
        static const bool test_run = [] {
            for (char** e = _environ; e && *e; ++e)
                if (std::strncmp(*e, "OMSI_TEST_", 10) == 0 && (*e)[std::strcspn(*e, "=")] == '=' &&
                    (*e)[std::strcspn(*e, "=") + 1] != '\0' && (*e)[std::strcspn(*e, "=") + 1] != '0')
                    return true;
            return false;
        }();
        if (test_run) {
            log::info("skip tile write (test run) " + omsi::path_utf8(tile.path.filename()));
            return;
        }
        if (!is_away_save(tile)) sync_tile_lists_only(tile);
        if (!cfg.workspace || cfg.workspace->actual_dir.empty()) {
            log::warn("refused tile write: no workspace (would hit live map) " + omsi::path_utf8(tile.path));
            return;
        }
        const auto write_path = map::workspace_overlay_write_path(*cfg.workspace, tile.path);
        if (write_path.empty()) {
            log::warn("refused tile write outside workspace: " + omsi::path_utf8(tile.path));
            return;
        }
        const auto read_fb =
            map::workspace_tile_map_for_read(cfg.workspace ? &*cfg.workspace : nullptr, tile.path);
        if (!map::write_tile_map_file(write_path, tile, cfg.omsi_root, read_fb)) {
            log::warn("persist tile failed " + omsi::path_utf8(write_path));
        }
    };
    auto tile_dirty_key = [](std::int32_t gx, std::int32_t gy) -> std::int64_t {
        return (static_cast<std::int64_t>(gx) << 32) | static_cast<std::uint32_t>(gy);
    };
    std::unordered_set<std::int64_t> dirty_tile_keys;
    // Unsaved changes written into the edit copy every few seconds, for a crash (mod_keep_edits.inc.cpp)
    std::unordered_map<std::int64_t, std::uint64_t> keep_marks; // tile -> number of its last mark
    std::uint64_t keep_mark_n = 0;
    std::future<void> keep_job; // the tile being written
    const auto keep_wait = [&]() {
        if (keep_job.valid()) keep_job.wait();
    };
    auto mark_tile_dirty = [&](std::int32_t gx, std::int32_t gy) {
        // (diagnostic: the first marks of a session with their call stack as module RVAs - a session
        //  nobody edited asked on exit whether to keep *_actual and wrote tiles)
        static int s_dirty_logged = 0;
        if (s_dirty_logged < 6 && dirty_tile_keys.count(tile_dirty_key(gx, gy)) == 0) {
            ++s_dirty_logged;
            void* frames[8]{};
            const USHORT n = RtlCaptureStackBackTrace(0, 8, frames, nullptr);
            const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
            std::string st;
            char b[24];
            for (USHORT k = 0; k < n; ++k) {
                std::snprintf(b, sizeof(b), " 0x%llx",
                              static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(frames[k]) - base));
                st += b;
            }
            log::info("tile dirty (" + std::to_string(gx) + "," + std::to_string(gy) + ") rva:" + st);
        }
        dirty_tile_keys.insert(tile_dirty_key(gx, gy));
        keep_marks[tile_dirty_key(gx, gy)] = ++keep_mark_n;
        if (cfg.had_map_edits_out) *cfg.had_map_edits_out = true;
    };
    auto persist_editor_xy = [&](float ex, float ey) {
        // Mark dirty only — stream unload / Ctrl+S write the tile. Avoids blocking I/O on every edit.
        if (auto* t = find_tile_mut_xy(ex, ey)) {
            mark_tile_dirty(t->grid_x, t->grid_y);
        }
    };
    // (an attached object may stand over the edge of the tile that holds it)
    auto persist_attached = [&](std::int32_t id) {
        const std::int32_t root = attach_root_id(id);
        if (root == id) return;
        if (const auto* r = find_edit_obj_mut(root)) persist_editor_xy(r->position.x, r->position.y);
    };
    // Turns an object to a heading of the map; sync_object_gpu goes after it. An attached one keeps its parent's pose, so
    // the turn goes into its [attachObj]: that heading is the last rotation of the product, about the map's vertical, and
    // a degree there is a degree here. together: the ids turned at once - one whose parent is among them goes with it.
    auto turn_object_yaw = [&](map::MapObjectInst& o, float yaw, const std::vector<std::int32_t>* together = nullptr) {
        if (auto* a = find_attach_mut(o.id)) {
            if (together) {
                std::int32_t up = a->parent_id;
                for (int guard = 0; guard < 64; ++guard) {
                    if (std::find(together->begin(), together->end(), up) != together->end()) return;
                    const auto* b = find_attach_for_child(up);
                    if (!b) break;
                    up = b->parent_id;
                }
            }
            float d = std::fmod(yaw - o.rotation_deg.x, 360.f);
            d = d > 180.f ? d - 360.f : d < -180.f ? d + 360.f : d;
            if (std::fabs(d) > 1e-4f) a->extra_rot_x = std::fmod(a->extra_rot_x + d, 360.f), persist_attached(o.id);
        }
        o.rotation_deg.x = yaw;
    };
    // Mark BOTH old and new tile when something moves across a boundary (avoids
    // "edit disappears when returning to previous tile").
    auto persist_editor_xy_move = [&](float old_ex, float old_ey, float new_ex, float new_ey) {
        persist_editor_xy(old_ex, old_ey);
        persist_editor_xy(new_ex, new_ey);
    };
    auto upsert_transient_spline = [&](const map::SplineInst& s) {
        for (auto& ts : transient_splines) {
            if (ts.id == s.id) {
                ts = s;
                return;
            }
        }
        transient_splines.push_back(s);
    };
    auto upsert_transient_object = [&](const map::MapObjectInst& o) {
        for (auto& to : transient_objects) {
            if (to.id == o.id) {
                to = o;
                return;
            }
        }
        transient_objects.push_back(o);
    };
    // Keep edits alive across tile stream: transient + dirty key so unload writes .map.
    auto touch_edited_spline = [&](map::SplineInst& s) {
        upsert_transient_spline(s);
        persist_editor_xy(s.position.x, s.position.y);
    };
    auto touch_edited_object = [&](map::MapObjectInst& o) {
        upsert_transient_object(o);
        persist_editor_xy(o.position.x, o.position.y);
    };
    struct AerialThumb {
        std::int32_t gx = 0, gy = 0;
        int w = 0, h = 0;
        std::vector<std::uint8_t> bgr;
    };
    std::unordered_map<std::int64_t, AerialThumb> aerial_thumbs;
    auto aerial_key = [](std::int32_t gx, std::int32_t gy) -> std::int64_t {
        return (static_cast<std::int64_t>(gx) << 32) | static_cast<std::uint32_t>(gy);
    };
    auto load_aerial_thumb = [&](std::int32_t gx, std::int32_t gy, const std::filesystem::path& jpg) -> const AerialThumb* {
        const std::int64_t key = aerial_key(gx, gy);
        if (const auto it = aerial_thumbs.find(key); it != aerial_thumbs.end()) return &it->second;
        std::ifstream in(jpg, std::ios::binary);
        if (!in) return nullptr;
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (bytes.empty()) return nullptr;
        IWICImagingFactory* factory = nullptr;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
            return nullptr;
        AerialThumb thumb{};
        thumb.gx = gx;
        thumb.gy = gy;
        IWICStream* stream = nullptr;
        if (SUCCEEDED(factory->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(reinterpret_cast<const BYTE*>(bytes.data())),
                       static_cast<DWORD>(bytes.size())))) {
            IWICBitmapDecoder* dec = nullptr;
            if (SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &dec))) {
                IWICBitmapFrameDecode* frame = nullptr;
                if (SUCCEEDED(dec->GetFrame(0, &frame))) {
                    IWICFormatConverter* conv = nullptr;
                    if (SUCCEEDED(factory->CreateFormatConverter(&conv)) &&
                        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr,
                                                 0.f, WICBitmapPaletteTypeCustom))) {
                        UINT fw = 0, fh = 0;
                        conv->GetSize(&fw, &fh);
                        thumb.w = static_cast<int>(fw);
                        thumb.h = static_cast<int>(fh);
                        thumb.bgr.resize(static_cast<std::size_t>(fw) * static_cast<std::size_t>(fh) * 3);
                        if (SUCCEEDED(conv->CopyPixels(nullptr, fw * 3, static_cast<UINT>(thumb.bgr.size()),
                                                        thumb.bgr.data()))) {
                            aerial_thumbs.emplace(key, std::move(thumb));
                        }
                        conv->Release();
                    }
                    frame->Release();
                }
                dec->Release();
            }
        }
        if (stream) stream->Release();
        factory->Release();
        const auto it = aerial_thumbs.find(key);
        return it != aerial_thumbs.end() ? &it->second : nullptr;
    };
    auto invalidate_aerial_thumb = [&](std::int32_t gx, std::int32_t gy) {
        aerial_thumbs.erase(aerial_key(gx, gy));
    };
    auto sample_ground_luminance = [&](float ex, float ey) -> float {
        float base = 0.42f;
        if (geo_settings.tile_aerial_visible) {
            if (map::MapTileData* tile = find_tile_mut_xy(ex, ey)) {
                if (const auto jpg = map::find_tile_aerial_jpg(cfg.omsi_root, cfg.global.root, tile->path)) {
                    if (const AerialThumb* thumb = load_aerial_thumb(tile->grid_x, tile->grid_y, *jpg)) {
                        const auto [rx, ry] = tile_rel(tile->grid_x, tile->grid_y);
                        const float size_m = tile_size_at(tile->grid_x, tile->grid_y);
                        const float lx = (std::max)(0.f, (std::min)(size_m, ex - rx));
                        const float ly = (std::max)(0.f, (std::min)(size_m, ey - ry));
                        const int px =
                            (std::max)(0, (std::min)(thumb->w - 1, static_cast<int>(lx / size_m * thumb->w)));
                        const int py =
                            (std::max)(0, (std::min)(thumb->h - 1, static_cast<int>((1.f - ly / size_m) * thumb->h)));
                        const std::size_t i =
                            (static_cast<std::size_t>(py) * static_cast<std::size_t>(thumb->w) +
                             static_cast<std::size_t>(px)) *
                            3;
                        if (i + 2 < thumb->bgr.size()) {
                            const float b = thumb->bgr[i] / 255.f;
                            const float g = thumb->bgr[i + 1] / 255.f;
                            const float r = thumb->bgr[i + 2] / 255.f;
                            base = 0.114f * b + 0.587f * g + 0.299f * r;
                        }
                    }
                }
            }
        }
        float eye_x = 0.f, eye_y = 0.f, eye_z = 0.f;
        camera.eye_position(eye_x, eye_y, eye_z);
        const float dx = ex - eye_x;
        const float dy = ey - eye_y;
        const float dz = -eye_z;
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float view_factor = (len > 1.e-4f) ? (std::max)(0.25f, dz / len) : 1.f;
        return base * view_factor;
    };
    auto persist_all_loaded_tiles = [&]() {
        for (auto& tile : world.tiles_mut()) sync_and_write_tile(tile);
        auto held = std::move(away_save); // (a save going on points at them)
        collect_away_tiles();
        for (auto& tile : away_save) sync_and_write_tile(*tile);
        away_save = std::move(held);
    };
    // Ctrl+S / Load map: *_actual always; optional overwrite live .map (.bak) or "cambios/" dump.
    bool save_job_active = false;
    // save_overwrite_original already declared near entrypoints_dirty (used by flush lambda).
    std::size_t save_job_i = 0;
    std::size_t save_job_n = 0;
    std::vector<map::MapTileData*> save_job_queue;
    std::filesystem::path save_cambios_dir;
    std::filesystem::path save_live_dir; // original map folder (set when Ctrl+S starts)
    auto mirror_tt_to_destination = [&]() {
        auto& m = omsi::tt::global_tt_man();
        if (m.data.root.empty()) return;
        if (save_overwrite_original && !save_live_dir.empty())
            (void)omsi::tt::mirror_ttdata(m.data.root, save_live_dir / m.data.root.filename());
        else if (!save_cambios_dir.empty())
            (void)omsi::tt::mirror_ttdata(m.data.root, save_cambios_dir / m.data.root.filename());
    };
    auto write_one_save_tile = [&](map::MapTileData& tile) -> bool {
        if (!is_away_save(tile)) sync_tile_lists_only(tile);
        std::filesystem::path actual_path = tile.path;
        std::filesystem::path read_fb = tile.path;
        if (cfg.workspace && !cfg.workspace->actual_dir.empty()) {
            const auto wp = map::workspace_overlay_write_path(*cfg.workspace, tile.path);
            if (!wp.empty()) actual_path = wp;
            read_fb = map::workspace_tile_map_for_read(cfg.workspace ? &*cfg.workspace : nullptr, tile.path);
        }
        bool ok = map::write_tile_map_file(actual_path, tile, cfg.omsi_root, read_fb);
        if (ok && save_overwrite_original) {
            std::filesystem::path live_path;
            if (cfg.workspace && !cfg.workspace->actual_dir.empty())
                live_path = map::workspace_live_tile_path(*cfg.workspace, tile.path);
            else
                live_path = map::live_map_dir_from_folder(cfg.global.root) / tile.path.filename();
            if (!live_path.empty()) {
                std::error_code mk;
                std::filesystem::create_directories(live_path.parent_path(), mk);
                if (!map::backup_file_timestamped_bak(live_path)) {
                    log::warn("save bak failed " + omsi::path_utf8(live_path));
                    ok = false;
                } else if (!map::write_tile_map_file(live_path, tile, cfg.omsi_root, read_fb)) {
                    log::warn("save original failed " + omsi::path_utf8(live_path));
                    ok = false;
                }
            }
        } else if (ok && !save_overwrite_original && !save_cambios_dir.empty()) {
            const auto out_path = save_cambios_dir / tile.path.filename();
            if (!map::write_tile_map_file(out_path, tile, cfg.omsi_root, read_fb)) {
                log::warn("save cambios failed " + omsi::path_utf8(out_path));
                ok = false;
            }
        }
        if (ok) dirty_tile_keys.erase(tile_dirty_key(tile.grid_x, tile.grid_y));
        return ok;
    };
    // Terrain edits live in memory (GPU is refreshed from the height field); the .terrain files are written on Save.
    std::unordered_set<std::int64_t> terrain_dirty_tiles;
    std::function<void()> flush_terrain_for_save;
    // after a save: copy what changed in the edit copy into maps\<Name> + restore point
    auto publish_saved_map = [&]() -> std::string {
        if (!cfg.workspace || cfg.workspace->actual_dir.empty()) return {};
        bool pub_ok = true;
        const auto n = map::publish_workspace_to_live(*cfg.workspace, "Guardado", &pub_ok);
        if (!pub_ok) return omsi::ui::i18n::tr_lit(" — ERROR copiando al mapa (ver logfile)");
        if (n == 0) return {};
        return omsi::ui::i18n::tr_lit(" — en el mapa (") + std::to_string(n) +
               omsi::ui::i18n::tr_lit(" archivos) + punto de restauración");
    };
    // Tiles that came back with things changed or deleted while they were out, and not saved yet: to be written too.
    auto mark_tiles_back = [&]() {
        std::set<TileAt> loaded, known;
        for (const auto& t : world.tiles()) loaded.insert({t.grid_x, t.grid_y});
        for (const auto& g : cfg.global.tiles) known.insert({g.grid_x, g.grid_y});
        const auto check = [&](auto& away, const auto& items, const auto& deleted, auto list, const auto& same) {
            std::erase_if(away, [&](const auto& e) { return !known.count(e.second); });
            std::unordered_map<std::int32_t, TileAt> back;
            for (const auto& [id, at] : away)
                if (loaded.count(at)) back.emplace(id, at);
            if (back.empty()) return;
            std::unordered_map<std::int32_t, const std::decay_t<decltype(items[0])>*> now;
            for (const auto& x : items)
                if (back.count(x.id)) now.emplace(x.id, &x);
            for (const auto& t : world.tiles()) {
                const TileAt here{t.grid_x, t.grid_y};
                for (const auto& was : list(t)) {
                    const auto b = back.find(was.id);
                    if (b == back.end() || b->second != here) continue;
                    const auto it = now.find(was.id);
                    bool changed = deleted.count(was.id) != 0;
                    if (it != now.end()) {
                        auto c = away_local(*it->second, here);
                        changed = !same(c, was);
                    }
                    if (!changed) continue;
                    mark_tile_dirty(t.grid_x, t.grid_y);
                    break;
                }
            }
            for (const auto& [id, at] : back) away.erase(id);
        };
        check(away_home_obj, edit_objects, editor_deleted_object_ids, [](const map::MapTileData& t) -> const auto& { return t.objects; }, away_same_obj);
        check(away_home_spl, edit_splines, editor_deleted_spline_ids, [](const map::MapTileData& t) -> const auto& { return t.splines; }, away_same_spl);
        // a street deleted and saved with its tile out, brought back by an undo with it in: what stood along it too
        for (const auto& [id, cut] : away_posts) {
            if (cut.v.empty() || !loaded.count(cut.tile)) continue;
            const bool here = std::any_of(edit_splines.begin(), edit_splines.end(), [&, id = id](const auto& s) { return s.id == id; });
            if (!here) continue;
            for (const auto& t : world.tiles()) {
                if (TileAt{t.grid_x, t.grid_y} != cut.tile) continue;
                if (std::any_of(t.splines.begin(), t.splines.end(), [&, id = id](const auto& s) { return s.id == id; })) break;
                for (const auto& a : cut.v) {
                    if (std::any_of(edit_spline_attachments.begin(), edit_spline_attachments.end(),
                                    [&](const auto& e) { return e.att.instance_id == a.instance_id; }))
                        continue;
                    EditSplineAttachmentEntry e{};
                    e.att = a;
                    e.tile_gx = t.grid_x;
                    e.tile_gy = t.grid_y;
                    e.tile_spline_count = static_cast<std::int32_t>(t.splines.size());
                    e.parent_spline_id = id;
                    edit_spline_attachments.push_back(std::move(e));
                }
                mark_tile_dirty(t.grid_x, t.grid_y);
                break;
            }
        }
    };
    std::unordered_set<std::int32_t> posts_traded; // streets that took what stands along them to another tile
    // What went from one tile to another is written in both (only the new one: it would be in the two files), and what was
    // moved past the edge of the map in the tile it is kept in.
    auto mark_tiles_that_trade = [&]() {
        mark_tiles_back();
        note_edge_homes();
        const auto spots = tile_spots();
        const auto mark = [&](const std::pair<std::int32_t, std::int32_t>& at) {
            for (const auto& t : spots)
                if (t.gx == at.first && t.gy == at.second) return mark_tile_dirty(at.first, at.second);
        };
        const auto check = [&](const auto& items, const auto& homes, auto list) {
            struct At {
                std::pair<std::int32_t, std::int32_t> tile;
                float x, y;
            };
            std::unordered_multimap<std::int32_t, At> now;
            now.reserve(items.size());
            for (const auto& i : items) now.emplace(i.id, At{file_tile_of(spots, homes, i.id, i.position.x, i.position.y), i.position.x, i.position.y});
            for (const auto& tile : world.tiles()) {
                const std::pair<std::int32_t, std::int32_t> here{tile.grid_x, tile.grid_y};
                const auto [rx, ry] = tile_rel(tile.grid_x, tile.grid_y);
                const float size_m = tile_size_at(tile.grid_x, tile.grid_y);
                for (const auto& was : list(tile)) {
                    const auto [a, b] = now.equal_range(was.id);
                    if (a == b) continue; // (deleted: its tile was marked then)
                    const At* same = nullptr;
                    for (auto it = a; it != b; ++it)
                        if (it->second.tile == here) same = &it->second;
                    if (!same) {
                        mark_tile_dirty(tile.grid_x, tile.grid_y);
                        for (auto it = a; it != b; ++it) mark(it->second.tile);
                        continue;
                    }
                    const float lx = same->x - rx, ly = same->y - ry;
                    if (std::next(a) == b && (lx < 0.f || ly < 0.f || lx > size_m || ly > size_m) &&
                        (std::fabs(lx - was.position.x) > 0.02f || std::fabs(ly - was.position.y) > 0.02f))
                        mark_tile_dirty(tile.grid_x, tile.grid_y);
                }
            }
            // an edit marks the tile it was made over: what leans over its tile's edge is written with its own
            for (const auto& [id, h] : homes) {
                const auto [a, b] = now.equal_range(id);
                for (auto it = a; it != b; ++it) {
                    const auto* over = find_tile_mut_xy(it->second.x, it->second.y);
                    if (over && it->second.tile != std::pair{over->grid_x, over->grid_y} && dirty_tile_keys.count(tile_dirty_key(over->grid_x, over->grid_y)))
                        mark(it->second.tile);
                }
            }
        };
        check(edit_objects, edge_home_obj, [](const map::MapTileData& t) -> const auto& { return t.objects; });
        check(edit_splines, edge_home_spl, [](const map::MapTileData& t) -> const auto& { return t.splines; });
        // what stands along a street goes with it (it stayed with the tile the street had left, and was lost there)
        if (!edit_spline_attachments.empty()) {
            std::map<TileAt, std::unordered_set<std::int32_t>> had;
            for (const auto& t : world.tiles())
                for (const auto& s : t.splines) had[{t.grid_x, t.grid_y}].insert(s.id);
            std::unordered_map<std::int32_t, TileAt> goes;
            for (const auto& s : edit_splines) goes.emplace(s.id, file_tile_of(spots, edge_home_spl, s.id, s.position.x, s.position.y));
            for (auto& e : edit_spline_attachments) {
                if (e.parent_spline_id <= 0) continue;
                const TileAt from{e.tile_gx, e.tile_gy};
                const auto to = goes.find(e.parent_spline_id);
                if (to == goes.end() || to->second == from) continue;
                const auto h = had.find(from);
                if ((h == had.end() || !h->second.count(e.parent_spline_id)) && !posts_traded.count(e.parent_spline_id)) continue;
                if (std::none_of(spots.begin(), spots.end(), [&](const TileSpot& t) { return TileAt{t.gx, t.gy} == to->second; })) continue;
                posts_traded.insert(e.parent_spline_id);
                mark(from);
                mark(to->second);
                e.tile_gx = to->second.first;
                e.tile_gy = to->second.second;
            }
        }
    };
    auto begin_save_job = [&]() -> bool {
        if (view_only) {
            panel.set_status(omsi::ui::i18n::tr_lit("Modo solo visualización — guardar bloqueado"));
            editor_log::event("VIEW_ONLY_BLOCK", "Ctrl+S / save");
            return false;
        }
        if (save_job_active) return false;
        if (sa_pause_lists) { // (the loading worker has the lists: the tiles would be written empty)
            panel.set_status(omsi::ui::i18n::tr_lit("Ctrl+S bloqueado (streaming)"));
            return false;
        }
        if (!map::active_chrono_dirs().empty()) {
            // the tiles hold the chrono scenarios laid over the map: saving would write them into the base map
            panel.set_status(omsi::ui::i18n::tr_lit("Vista de crono activa: volvé a «Mapa base (sin cronos)» en Vista para guardar"));
            return false;
        }
        if (omsi::coop::Session::get().role() == omsi::coop::Role::Guest) {
            // In a co-op room only the host writes the map: a guest's edits already live in the host's
            // editor (and stay there after the guest leaves, until the host saves or discards them).
            panel.set_status(omsi::ui::i18n::tr_lit("Sala cooperativa: solo el anfitrion guarda; tus cambios ya estan en su mapa"));
            return false;
        }
        if (cfg.beamng) return bng_save_hook ? bng_save_hook() : false; // no OMSI tiles in BeamNG mode
        keep_wait();
        if (flush_terrain_for_save) flush_terrain_for_save();
        mark_tiles_that_trade();
        save_job_queue.clear();
        away_save.clear();
        if (!dirty_tile_keys.empty()) collect_away_tiles();
        for (auto& tile : away_save) save_job_queue.push_back(tile.get());
        for (auto& tile : world.tiles_mut()) {
            if (dirty_tile_keys.count(tile_dirty_key(tile.grid_x, tile.grid_y)))
                save_job_queue.push_back(&tile);
        }
        if (save_job_queue.empty()) {
            // no tile in memory is dirty, but the edit copy may hold changes written right away (terrain,
            // global.cfg, textures, TTData): those still go into the map
            flush_entrypoints_to_disk_if_dirty();
            if (cfg.workspace && map::workspace_pending_changes(*cfg.workspace) > 0) {
                if (cfg.ctrl_s_saved_out) *cfg.ctrl_s_saved_out = true;
                panel.set_status(omsi::ui::i18n::tr_lit("Guardado") + publish_saved_map());
                return false;
            }
            panel.set_status(omsi::ui::i18n::tr_lit("Nada que guardar"));
            return false;
        }
        // Save = write the tiles into the edit copy, then publish what changed into the live map with a restore
        // point (Mapas > Puntos de restauracion). No more "original or cambios folder" question, no .bak files.
        save_overwrite_original = false;
        save_cambios_dir.clear();
        save_live_dir = cfg.workspace && !cfg.workspace->actual_dir.empty()
                            ? map::workspace_live_map_dir(*cfg.workspace)
                            : map::live_map_dir_from_folder(cfg.global.root);
        save_job_active = true;
        save_job_i = 0;
        save_job_n = save_job_queue.size();
        panel.set_status(omsi::ui::i18n::tr_lit("Guardando ") + std::to_string(save_job_n) + " .map...");
        editor_log::event("KEY_CTRL_S", "save_start n=" + std::to_string(save_job_n));
        return true;
    };
    auto pump_save_job = [&]() {
        if (!save_job_active) return;
        save_job_n = save_job_queue.size();
        if (save_job_i < save_job_queue.size()) {
            write_one_save_tile(*save_job_queue[save_job_i]);
            ++save_job_i;
        }
        if (save_job_i >= save_job_queue.size()) {
            save_job_active = false;
            if (cfg.ctrl_s_saved_out) *cfg.ctrl_s_saved_out = true;
            // TTimeTableMan_Save equivalent: flush TTData only with map save
            if (omsi::tt::global_tt_man().dirty || omsi::tt::global_tt_man().loaded) {
                if (omsi::tt::global_tt_man().data.root.empty())
                    omsi::tt::global_tt_man().data.root = cfg.global.root / "TTData";
                omsi::tt::global_tt_man().save();
                mirror_tt_to_destination();
            }
            flush_entrypoints_to_disk_if_dirty();

            std::string msg = omsi::ui::i18n::tr_lit("Guardado (") + std::to_string(save_job_n) + " .map)";
            if (omsi::tt::global_tt_man().loaded) msg += " + TTData";
            msg += publish_saved_map();
            panel.set_status(msg);
            log::info("editor Ctrl+S " + msg);
            editor_log::event("KEY_CTRL_S", "save_done n=" + std::to_string(save_job_n));
        }
    };
    auto finish_save_job = [&]() {
        if (!save_job_active) return;
        while (save_job_i < save_job_queue.size()) {
            write_one_save_tile(*save_job_queue[save_job_i]);
            ++save_job_i;
        }
        save_job_active = false;
        if (cfg.ctrl_s_saved_out) *cfg.ctrl_s_saved_out = true;
        if (omsi::tt::global_tt_man().dirty || omsi::tt::global_tt_man().loaded) {
            if (omsi::tt::global_tt_man().data.root.empty())
                omsi::tt::global_tt_man().data.root = cfg.global.root / "TTData";
            omsi::tt::global_tt_man().save();
            mirror_tt_to_destination();
        }
        flush_entrypoints_to_disk_if_dirty();
        std::string msg = omsi::ui::i18n::tr_lit("Guardado (") + std::to_string(save_job_n) + " .map)";
        if (omsi::tt::global_tt_man().loaded) msg += " + TTData";
        msg += publish_saved_map();
        panel.set_status(msg);
        log::info("editor save flush " + msg);
    };
    constexpr float kPathRailZLift = 0.f; // strict map_z + path.z (was +0.12 m)
    auto make_rail_strip = [&](const map::SplineInst& s, float width, float lat0, float h0) {
        std::vector<o3d::Vertex> verts;
        std::vector<std::uint32_t> inds;
        std::optional<float> chain_z;
        if (s.next_id != 0) {
            for (const auto& n : edit_splines)
                if (n.id == s.next_id) {
                    chain_z = spline::spline_mesh_chain_end_z(s, n.position.z);
                    break;
                }
        }
        const int segs = (std::max)(2, spline::omis_teile(s, chain_z));
        // Allow thin modern strips (width 0.06 → half 0.03); classic helper stays ≥0.2 m half.
        const float half = (width < 0.25f) ? (std::max)(0.02f, width * 0.5f) : (std::max)(0.2f, width * 0.5f);
        const float zlift = kPathRailZLift; // same lift as classic helper (no modern offset)
        constexpr float kPathTiling = 0.1f; // helper/path.sli [length] 10
        for (int i = 0; i <= segs; ++i) {
            const float along = s.length * (static_cast<float>(i) / static_cast<float>(segs));
            const auto L = spline::evaluate_spline(s, along, lat0 - half, h0, chain_z);
            const auto R = spline::evaluate_spline(s, along, lat0 + half, h0, chain_z);
            o3d::Vertex a{}, b{};
            a.position[0] = L.x; a.position[1] = L.y; a.position[2] = L.z + zlift;
            b.position[0] = R.x; b.position[1] = R.y; b.position[2] = R.z + zlift;
            a.normal[2] = b.normal[2] = 1.f;
            a.uv[0] = 0.f;
            b.uv[0] = 1.f;
            a.uv[1] = b.uv[1] = along * kPathTiling;
            verts.push_back(a);
            verts.push_back(b);
            if (i > 0) {
                const std::uint32_t i0 = static_cast<std::uint32_t>((i - 1) * 2);
                const std::uint32_t i1 = i0 + 1;
                const std::uint32_t i2 = static_cast<std::uint32_t>(i * 2);
                const std::uint32_t i3 = i2 + 1;
                inds.insert(inds.end(), {i0, i2, i1, i1, i2, i3});
            }
        }
        return std::make_pair(std::move(verts), std::move(inds));
    };
    map_editor::PathEditorState sco_path_edit;
    std::map<std::filesystem::path, std::vector<std::string>> sco_headers; // the .sco whose props were applied: their header now (undo writes it)
    panel.set_path_editor_state(&sco_path_edit);
#include "modules/mod_path_rails.inc.cpp"
path_rails_spline_commit_hook = [&](std::int32_t id) { mark_path_rails_dirty_spline_id(id); };
