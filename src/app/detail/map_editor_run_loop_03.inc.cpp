        }
        sync_adjust_hud();
        tick_spline_gradient_terrain_live();
        {
            static bool v_was = false;
            const bool v_now = hotkey_down(GLFW_KEY_V, sc_vk(ui::EditorAction::Paste, 'V'));
            const bool ctrl_v = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            if (v_now && !v_was && ctrl_v && view_only) {
                panel.set_status(omsi::ui::i18n::tr_lit("Modo solo visualización — Ctrl+V (pegar) bloqueado"));
                editor_log::event("VIEW_ONLY_BLOCK", "Ctrl+V paste");
            } else if (v_now && !v_was && ctrl_v && sco_path_edit.active && !sco_path_edit.clip.empty()) {
                push_undo("sco_path_paste");
                for (auto p : sco_path_edit.clip) sco_path_edit.paths.push_back(std::move(p));
                sco_path_edit.sel = static_cast<int>(sco_path_edit.paths.size()) - 1;
                auto& np = sco_path_edit.paths.back();
                sco_path_edit.placing = true;
                sco_path_edit.moving = true;
                sco_path_edit.rotating = sco_path_edit.following = false;
                sco_path_edit.grab_lx = np.x;
                sco_path_edit.grab_ly = np.y;
                sco_path_edit.grab_lz = np.z;
                sco_path_edit.grab_hdg = np.heading_deg;
                sco_path_edit.grab_len = np.length;
                sco_path_edit.grab_radius = np.radius;
                sco_path_edit.dirty = true;
                edit_mode = EditMode::Grab;
                grabbing = true;
                rebuild_path_rails_for_owner(sco_path_edit.object_id, true);
                sco_path_arm_live();
                panel.set_status(omsi::ui::i18n::tr_lit("Pegar paths — mouse coloca (z local .sco), LMB asienta"));
            } else if (v_now && !v_was && ctrl_v && edit_mode == EditMode::None &&
                (marquee.phase == MarqueePhase::None || (marquee.phase == MarqueePhase::Select && !marquee.dragging)) && clipboard.valid &&
                (!clipboard.objects.empty() || !clipboard.splines.empty())) {
                push_undo("paste_clipboard");
                float paste_x = clipboard.pivot_x;
                float paste_y = clipboard.pivot_y;
                {
                    float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
                    input::cursor_to_framebuffer(window, mx, my, fw, fh);
                    camera.ground_z = camera.target_z;
                    if (const auto hit = camera.hit_ground_xy(mx, my, fw, fh)) {
                        paste_x = hit->x;
                        paste_y = hit->y;
                    }
                }
                marquee = {};
                marquee.phase = MarqueePhase::Placing;
                marquee.intent = MarqueeIntent::Clone;
                marquee.anchor_x = paste_x;
                marquee.anchor_y = paste_y;
                for (const auto& src : clipboard.objects) {
                    auto c = src;
                    c.id = next_object_id();
                    c.position.x = paste_x + (src.position.x - clipboard.pivot_x);
                    c.position.y = paste_y + (src.position.y - clipboard.pivot_y);
                    edit_objects.push_back(c);
                    spawn_editor_object_gpu(edit_objects.back());
                    upsert_transient_object(edit_objects.back());
                    marquee.base_obj.push_back(edit_objects.back());
                    marquee.track_obj.push_back(static_cast<int>(edit_objects.size() - 1));
                    marquee.track_obj_ids.push_back(c.id);
                }
                // Al pegar: siempre borrar prev_id / next_id (no heredar links del original).
                for (const auto& src : clipboard.splines) {
                    auto c = src;
                    c.id = next_spline_id();
                    c.prev_id = 0;
                    c.next_id = 0;
                    c.position.x = paste_x + (src.position.x - clipboard.pivot_x);
                    c.position.y = paste_y + (src.position.y - clipboard.pivot_y);
                    remesh_spline(c);
                    if (auto* g = find_spline_gpu(c.id)) g->pinned = true;
                    edit_splines.push_back(c);
                    upsert_transient_spline(c);
                    marquee.base_spl.push_back(edit_splines.back());
                    marquee.track_spl.push_back(static_cast<int>(edit_splines.size() - 1));
                    marquee.track_spl_ids.push_back(c.id);
                }
                refresh_editor_lists();
                scenery_scripts.sync(edit_objects, cfg.omsi_root);
                update_marquee_placing(paste_x, paste_y);
                panel.set_status(omsi::ui::i18n::tr_lit("Pegado: mové mouse, LMB=place, Esc=cancel"));
                log::info("editor paste placing at mouse");
            }
            v_was = v_now;
        }
        main_watchdog.mark("M.dispatch.L03_87");
        {
            static bool a_was = false;
            static double last_a_time = 0.0;
            const bool aa_btn = sco_path_edit.active && sco_path_edit.req_aa_toggle;
            if (aa_btn) {
                a_was = false; // the AA button of the Paths tab toggles like a double A
                if (edit_mode != EditMode::None) sco_path_edit.req_aa_toggle = false;
            }
            const bool a_now =
                aa_btn || hotkey_down(GLFW_KEY_A, edit_mode == EditMode::Mesh ? 'A' : sc_vk(ui::EditorAction::Autofill, 'A'));
            if (a_now && !a_was && view_only) {
                panel.set_status(omsi::ui::i18n::tr_lit("Modo solo visualización — A (autofill) bloqueado"));
                editor_log::event("VIEW_ONLY_BLOCK", "A autofill");
            } else if (a_now && !a_was && edit_mode == EditMode::Mesh) {
                if (!ImGui::GetIO().WantTextInput) {
                    if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) shape_menu_req = !mesh_xform.active; // Shift+A: add a shape
                    else mesh_toggle_select_all();
                }
            } else if (a_now && !a_was && sco_path_edit.active && edit_mode == EditMode::None) {
                const double now = glfwGetTime();
                if (now - last_a_time < 0.45 || sco_path_edit.req_aa_toggle) {
                    sco_path_edit.req_aa_toggle = false;
                    sco_path_edit.aa_mode = !sco_path_edit.aa_mode;
                    autofill_path_mode = sco_path_edit.aa_mode;
                    autofill_path_stage = 0;
                    autofill_path_a = {};
                    autofill_path_b = {};
                    sco_path_edit.aa_a = {};
                    if (sco_path_edit.aa_mode) {
                        show_path_ends = true;
                        show_path_rails = true;
                        if (path_rails.empty()) ensure_path_rails_build_started();
                        else {
                            for (auto& r : path_rails)
                                if (r.alive) renderer.set_chunk_visible(r.chunk, true);
                        }
                        panel.set_status(omsi::ui::i18n::tr_lit("AA paths: 1) clic en el extremo de salida  2) clic en otro extremo o en el suelo"));
                    } else {
                        panel.set_status("AA paths OFF");
                    }
                }
                last_a_time = now;
            } else if (a_now && !a_was && edit_mode == EditMode::None) {
                const double now = glfwGetTime();
                if (now - last_a_time < 0.45) {
                    autofill_path_mode = !autofill_path_mode;
                    autofill_path_stage = 0;
                    autofill_path_a = {};
                    autofill_path_b = {};
                    if (autofill_path_mode) {
                        autofill_spline_ends = false;
                        panel.set_autofill(false);
                        show_path_ends = true;
                        show_path_rails = true;
                        if (path_rails.empty()) ensure_path_rails_build_started();
                        else {
                            for (auto& r : path_rails)
                                if (r.alive) renderer.set_chunk_visible(r.chunk, true);
                        }
                        panel.set_status(omsi::ui::i18n::tr_lit("Path autofill: hover/click start path endpoint"));
                        log::info("editor path autofill ON");
                    } else {
                        panel.set_status("Path autofill OFF");
                        log::info("editor path autofill OFF");
                    }
                } else {
                    autofill_path_mode = false;
                    autofill_path_stage = 0;
                    if (selected_spline < 0) {
                        panel.set_status(omsi::ui::i18n::tr_lit("Autofill: select a spline first"));
                        log::warn("editor autofill: no spline selected");
                    } else {
                        autofill_spline_ends = !autofill_spline_ends;
                        if (autofill_spline_ends) show_spline_ends = true;
                        panel.set_autofill(autofill_spline_ends);
                        panel.set_status(autofill_spline_ends
                                             ? omsi::ui::i18n::tr_lit("Autofill ON: click another start/end (hand cursor)")
                                             : "Autofill OFF");
                        log::info(std::string("editor autofill ") + (autofill_spline_ends ? "ON" : "OFF"));
                        editor_log::event("KEY_A",
                                          std::string("autofill_spline=") + (autofill_spline_ends ? "ON" : "OFF") +
                                              " | " + session_state());
                    }
                }
                last_a_time = now;
            }
            a_was = a_now;
            sco_path_edit.req_aa_toggle = false;
        }

        if (ev.tool_changed) {
            selected_entrypoint = -1;
            if (ev.tool == ui::EditorTool::Tile) tile_frame_empty_pool_dirty = true;
            // Keep object/spline selection when switching tabs (attach / cross-select).
            // Only clear props if nothing remains selected.
            if (selected_object < 0 && selected_spline < 0) {
                panel.clear_selection_props();
                panel.set_selection_text("(none)");
            }
        }
        if (ev.teleport_entry >= 0 &&
            static_cast<std::size_t>(ev.teleport_entry) < cfg.global.entrypoints.size())
            teleport_camera_to_entrypoint(
                cfg.global.entrypoints[static_cast<std::size_t>(ev.teleport_entry)], "event");
        if (ev.select_catalog_object >= 0) {
            const int sel = panel.catalog_object_sel();
            if (sel >= 0 && static_cast<std::size_t>(sel) < panel.catalog_objects().size())
                sticky_sco_path = panel.catalog_objects()[static_cast<std::size_t>(sel)].path;
        }
        if (ev.select_catalog_spline >= 0) {
            const int sel = panel.catalog_spline_sel();
            if (sel >= 0 && static_cast<std::size_t>(sel) < panel.catalog_splines().size()) {
                sticky_sli_path = panel.catalog_splines()[static_cast<std::size_t>(sel)].path;
                const auto& new_path = sticky_sli_path;
                // (only a pick in the catalog gets here: take_events no longer sends the choice every frame - applied
                //  every frame, any selection made after another spline was shown took that spline's .sli)
                std::vector<int> targets;
                if (!group_sel_spl.empty()) {
                    std::filesystem::path match;
                    if (selected_spline >= 0 &&
                        static_cast<std::size_t>(selected_spline) < edit_splines.size())
                        match = edit_splines[static_cast<std::size_t>(selected_spline)].sli_path;
                    else if (group_sel_spl.front() >= 0 &&
                             static_cast<std::size_t>(group_sel_spl.front()) < edit_splines.size())
                        match = edit_splines[static_cast<std::size_t>(group_sel_spl.front())].sli_path;
                    for (int gi : group_sel_spl) {
                        if (gi < 0 || static_cast<std::size_t>(gi) >= edit_splines.size()) continue;
                        if (edit_splines[static_cast<std::size_t>(gi)].sli_path == match)
                            targets.push_back(gi);
                    }
                } else if (selected_spline >= 0 &&
                           static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                    targets.push_back(selected_spline);
                }
                int n_sli = 0;
                for (int ti : targets) {
                    auto& s = edit_splines[static_cast<std::size_t>(ti)];
                    if (s.sli_path == new_path) continue;
                    if (n_sli == 0) push_undo("replace_sli");
                    s.sli_path = new_path;
                    // Full remesh; apply_spline_gpu_meshes clears old strips on sli change.
                    remesh_spline(s, false);
                    upsert_transient_spline(s);
                    persist_editor_xy(s.position.x, s.position.y);
                    // Keep in-memory tile.splines in sync so stream unload/reload cannot
                    // revive the previous .sli mesh from stale tile data.
                    if (map::MapTileData* tile = find_tile_mut_xy(s.position.x, s.position.y)) {
                        sync_tile_lists_only(*tile);
                        mark_tile_dirty(tile->grid_x, tile->grid_y);
                    }
                    ++n_sli;
                }
                if (n_sli > 0) {
                    if (selected_spline >= 0 &&
                        static_cast<std::size_t>(selected_spline) < edit_splines.size())
                        show_spline_at(static_cast<std::size_t>(selected_spline));
                    panel.set_status("SLI " + omsi::path_utf8(new_path.filename()) + " x" + std::to_string(n_sli));
                }
            }
        }
        if (ev.select_object_id > 0 || ev.select_object_index >= 0) {
            const int prev_obj = selected_object;
            selected_object = -1;
            if (ev.select_object_id > 0) {
                for (std::size_t i = 0; i < edit_objects.size(); ++i) {
                    if (edit_objects[i].id != ev.select_object_id) continue;
                    selected_object = static_cast<int>(i);
                    break;
                }
            } else if (static_cast<std::size_t>(ev.select_object_index) < edit_objects.size()) {
                selected_object = ev.select_object_index;
            }
            if (selected_object >= 0 &&
                static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                selected_spline = -1;
                show_object_at(static_cast<std::size_t>(selected_object));
                const auto oid = edit_objects[static_cast<std::size_t>(selected_object)].id;
                const bool add_grp = panel.imgui_state().object_multi_pick ||
                                     ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) ||
                                     ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) ||
                                     ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
                if (add_grp) {
                    if (prev_obj >= 0 && prev_obj != selected_object &&
                        static_cast<std::size_t>(prev_obj) < edit_objects.size() &&
                        std::find(group_sel_obj.begin(), group_sel_obj.end(), prev_obj) == group_sel_obj.end()) {
                        group_sel_obj.push_back(prev_obj);
                        group_sel_obj_ids.push_back(edit_objects[static_cast<std::size_t>(prev_obj)].id);
                    }
                    const auto it = std::find(group_sel_obj.begin(), group_sel_obj.end(), selected_object);
                    if (it != group_sel_obj.end()) {
                        group_sel_obj.erase(it);
                        group_sel_obj_ids.erase(std::remove(group_sel_obj_ids.begin(), group_sel_obj_ids.end(), oid),
                                                group_sel_obj_ids.end());
                    } else {
                        group_sel_obj.push_back(selected_object);
                        group_sel_obj_ids.push_back(oid);
                    }
                    panel.set_status(omsi::ui::i18n::tr_lit("Grupo: ") + std::to_string(group_sel_obj.size()) + " obj, " +
                                     std::to_string(group_sel_spl.size()) + " spl");
                } else {
                    const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                    camera.target_x = o.position.x;
                    camera.target_y = o.position.y;
                    camera.target_z = o.position.z + sample_terrain_editor_xy(o.position.x, o.position.y);
                    camera.radius = 35.f;
                }
            } else if (ev.select_object_id > 0) {
                for (std::size_t ei = 0; ei < edit_spline_attachments.size(); ++ei) {
                    if (edit_spline_attachments[ei].att.instance_id != ev.select_object_id) continue;
                    select_spline_attachment_entry(ei);
                    const auto& entry = edit_spline_attachments[ei];
                    if (const map::SplineInst* sp = resolve_edit_spline_for_attach(entry)) {
                        const auto pose = map::compute_spline_attachment_pose(
                            *sp, entry.att,
                            entry.att.offset_along - map::spline_local_length(*sp),
                            spline::resolve_spline_mesh_chain_end_z(*sp, spline_chain_z_for_attach()));
                        camera.target_x = pose.x;
                        camera.target_y = pose.y;
                        camera.target_z = pose.z;
                        camera.radius = 35.f;
                    }
                    break;
                }
            }
        }
        if (ev.select_spline_id > 0 || ev.select_spline_index >= 0) {
            const int prev_spl = selected_spline;
            selected_spline = -1;
            if (ev.select_spline_id > 0) {
                for (std::size_t i = 0; i < edit_splines.size(); ++i) {
                    if (edit_splines[i].id != ev.select_spline_id) continue;
                    selected_spline = static_cast<int>(i);
                    break;
                }
            } else if (static_cast<std::size_t>(ev.select_spline_index) < edit_splines.size()) {
                selected_spline = ev.select_spline_index;
            }
            if (selected_spline >= 0 &&
                static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                selected_object = -1;
                show_spline_at(static_cast<std::size_t>(selected_spline));
                const auto sid = edit_splines[static_cast<std::size_t>(selected_spline)].id;
                const bool add_grp = panel.imgui_state().spline_multi_pick ||
                                     ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) ||
                                     ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) ||
                                     ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
                if (add_grp) {
                    if (prev_spl >= 0 && prev_spl != selected_spline &&
                        static_cast<std::size_t>(prev_spl) < edit_splines.size() &&
                        std::find(group_sel_spl.begin(), group_sel_spl.end(), prev_spl) == group_sel_spl.end()) {
                        group_sel_spl.push_back(prev_spl);
                        group_sel_spl_ids.push_back(edit_splines[static_cast<std::size_t>(prev_spl)].id);
                    }
                    const auto it = std::find(group_sel_spl.begin(), group_sel_spl.end(), selected_spline);
                    if (it != group_sel_spl.end()) {
                        group_sel_spl.erase(it);
                        group_sel_spl_ids.erase(std::remove(group_sel_spl_ids.begin(), group_sel_spl_ids.end(), sid),
                                                group_sel_spl_ids.end());
                    } else {
                        group_sel_spl.push_back(selected_spline);
                        group_sel_spl_ids.push_back(sid);
                    }
                    panel.set_status(omsi::ui::i18n::tr_lit("Grupo: ") + std::to_string(group_sel_obj.size()) + " obj, " +
                                     std::to_string(group_sel_spl.size()) + " spl");
                } else {
                    const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                    const auto mid = spline::evaluate_spline(s, s.length * 0.5f);
                    camera.target_x = mid.x;
                    camera.target_y = mid.y;
                    camera.target_z = mid.z;
                    camera.radius = 40.f;
                }
            }
        }
        if (ev.apply_object && ev.object_edit.valid) {
            // Same as spline: one push per arm_undo (start of drag / button click)
            if (ev.undo_before_object)
                push_undo("object_panel_edit");
            bool respawn_sa = false;
            bool matched_obj = false;
            for (auto& o : edit_objects) {
                if (o.id != ev.object_edit.id) continue;
                matched_obj = true;
                if (const auto sa_it = spline_attach_obj_to_entry.find(o.id);
                    sa_it != spline_attach_obj_to_entry.end() &&
                    sa_it->second < edit_spline_attachments.size()) {
                    auto& entry = edit_spline_attachments[sa_it->second];
                    const float old_step = entry.att.repeat_step;
                    const float old_range = entry.att.repeat_range;
                    entry.att.object_text_lines = ev.object_edit.strings;
                    entry.att.object_text_line_count =
                        ev.object_edit.text_slot_count > 0
                            ? ev.object_edit.text_slot_count
                            : static_cast<std::int32_t>(ev.object_edit.strings.size());
                    entry.att.repeat_step = ev.object_edit.spline_repeat_step * attach_file_k(entry);
                    entry.att.repeat_range = ev.object_edit.spline_repeat_range * attach_file_k(entry);
                    if (std::abs(old_step - entry.att.repeat_step) > 1.e-4f ||
                        std::abs(old_range - entry.att.repeat_range) > 1.e-4f)
                        respawn_sa = true;
                    else if (const map::SplineInst* sp = resolve_edit_spline_for_attach(entry)) {
                        if (!map::spline_attach_from_panel(*sp, ev.object_edit.x, ev.object_edit.y,
                                                           ev.object_edit.z, entry.att))
                            panel.set_status(omsi::ui::i18n::tr_lit("Along fuera de rango (0..") +
                                             std::to_string(sp->length) + " m)");
                        else {
                            entry.att.align_terrain = ev.object_edit.spline_align_terrain;
                            entry.att.tangential = ev.object_edit.spline_tangential;
                            // own rotation is kept with "tangential" too (it only tilts the frame)
                            entry.att.rotation_y = ev.object_edit.rot;
                            entry.att.rotation_x = ev.object_edit.pitch;
                            entry.att.rotation_z = ev.object_edit.bank;
                            update_spline_attachment_entry_poses(sa_it->second,
                                                                   ev.object_edit.spline_tangential);
                            if (auto* tile = find_tile_mut_xy(o.position.x, o.position.y)) {
                                auto path = tile->path;
                                if (cfg.workspace) {
                                    const auto wr = map::workspace_tile_map_for_read(&*cfg.workspace, path);
                                    if (!wr.empty()) path = wr;
                                }
                                (void)path; // (the tile is written with this on save / unload: patched on disk now, undo could not take it back)
                                mark_tile_dirty(tile->grid_x, tile->grid_y);
                                terrain_align_gpu_dirty = true;
                            }
                        }
                    }
                } else if (auto* att = find_attach_mut(o.id)) {
                    // on another object: its place is the parent's point, and the turn is its own, in the [attachObj]
                    att->extra_rot_x = ev.object_edit.rot;
                    att->extra_rot_y2 = ev.object_edit.pitch;
                    att->extra_rot_z = ev.object_edit.bank;
                    if (att->align_terrain != ev.object_edit.spline_align_terrain) {
                        att->align_terrain = o.align_terrain = ev.object_edit.spline_align_terrain;
                        terrain_align_gpu_dirty = true;
                    }
                    sync_object_gpu(o);
                    persist_attached(o.id);
                } else {
                    {
                        const auto [wx, wy] = editor_to_world_xy(o.position.x, o.position.y);
                        const auto [home_gx, home_gy] = object_home_tile(o.id, wx, wy);
                        const auto [new_wx, new_wy] =
                            world_from_tile_local(ev.object_edit.x, ev.object_edit.y, home_gx, home_gy);
                        const auto [ex, ey] = world_to_editor_xy(new_wx, new_wy);
                        o.position.x = ex;
                        o.position.y = ey;
                    }
                    o.position.z = ev.object_edit.z;
                    o.rotation_deg.x = ev.object_edit.rot;
                    o.rotation_deg.y = ev.object_edit.pitch;
                    o.rotation_deg.z = ev.object_edit.bank;
                    o.align_terrain = ev.object_edit.spline_align_terrain;
                    if (o.align_terrain)
                        o.position.z = sample_terrain_editor_xy(o.position.x, o.position.y);
                    if (auto* tile = find_tile_mut_xy(o.position.x, o.position.y)) {
                        auto path = tile->path;
                        if (cfg.workspace) {
                            const auto wr = map::workspace_tile_map_for_read(&*cfg.workspace, path);
                            if (!wr.empty()) path = wr;
                        }
                        map::update_object_align_terrain_in_map(path, o.id, o.align_terrain);
                        mark_tile_dirty(tile->grid_x, tile->grid_y);
                        terrain_align_gpu_dirty = true;
                    }
                    sync_object_gpu(o);
                }
                o.strings = ev.object_edit.strings;
                o.string_line_count = ev.object_edit.text_slot_count > 0
                                          ? ev.object_edit.text_slot_count
                                          : static_cast<std::int32_t>(ev.object_edit.strings.size());
                if (o.string_line_count < static_cast<std::int32_t>(o.strings.size()))
                    o.string_line_count = static_cast<std::int32_t>(o.strings.size());
                if (ev.object_edit.tree_prefix == 3 && o.obj_type == 4 && o.strings.size() >= 3) {
                    const std::string tex = o.strings[0];
                    float th = o.tree_height, ta = o.tree_aspect;
                    try {
                        th = std::stof(o.strings[1]);
                    } catch (...) {
                    }
                    try {
                        ta = std::stof(o.strings[2]);
                    } catch (...) {
                    }
                    const bool tree_changed = tex != o.tree_texture || std::fabs(th - o.tree_height) > 1e-4f ||
                                              std::fabs(ta - o.tree_aspect) > 1e-4f;
                    if (!tex.empty()) o.tree_texture = tex;
                    if (th > 0.01f) o.tree_height = th;
                    if (ta > 0.01f) o.tree_aspect = ta;
                    o.strings.erase(o.strings.begin(), o.strings.begin() + 3);
                    o.string_line_count = (std::max)(0, o.string_line_count - 3);
                    if (tree_changed) spawn_editor_object_gpu(o);
                }
                fill_sco_map_extras(o);
                for (auto& a : edit_attachments) {
                    if (a.child_id != o.id) continue;
                    a.object_text_lines = ev.object_edit.strings;
                    a.object_text_line_count = o.string_line_count;
                    if (a.options_flag == 0 && a.object_text_line_count > 0) a.options_flag = 1;
                    break;
                }
                if (o.varparent_id != ev.object_edit.varparent_id)
                    apply_varparent(o, ev.object_edit.varparent_id);
                else
                    scenery_scripts.refresh_traffic_indices(edit_objects);
                for (auto& to : transient_objects) {
                    if (to.id == o.id) {
                        to = o;
                        break;
                    }
                }
                persist_editor_xy(o.position.x, o.position.y);
                {
                    std::int32_t gx = tile_gx, gy = tile_gy;
                    for (const auto& sp : scene_places) {
                        if (sp.alive && sp.object_id == o.id) { gx = sp.tile_gx; gy = sp.tile_gy; break; }
                    }
                    sync_object_entrypoint_to_global(o, gx, gy);
                }
                log::info("editor apply object id=" + std::to_string(o.id) +
                          " strings=" + std::to_string(o.strings.size()));
                break;
            }
            if (!matched_obj &&
                ev.object_edit.attach_kind == ui::EditorObjectProps::AttachKind::SplineAttach) {
                for (auto& entry : edit_spline_attachments) {
                    if (entry.att.instance_id != ev.object_edit.id) continue;
                    const float old_step = entry.att.repeat_step;
                    const float old_range = entry.att.repeat_range;
                    entry.att.object_text_lines = ev.object_edit.strings;
                    entry.att.object_text_line_count =
                        ev.object_edit.text_slot_count > 0
                            ? ev.object_edit.text_slot_count
                            : static_cast<std::int32_t>(ev.object_edit.strings.size());
                    entry.att.repeat_step = ev.object_edit.spline_repeat_step * attach_file_k(entry);
                    entry.att.repeat_range = ev.object_edit.spline_repeat_range * attach_file_k(entry);
                    if (std::abs(old_step - entry.att.repeat_step) > 1.e-4f ||
                        std::abs(old_range - entry.att.repeat_range) > 1.e-4f)
                        respawn_sa = true;
                    else if (const map::SplineInst* sp = resolve_edit_spline_for_attach(entry)) {
                        if (!map::spline_attach_from_panel(*sp, ev.object_edit.x, ev.object_edit.y,
                                                           ev.object_edit.z, entry.att))
                            panel.set_status(omsi::ui::i18n::tr_lit("Along fuera de rango (0..") +
                                             std::to_string(sp->length) + " m)");
                        else {
                            entry.att.align_terrain = ev.object_edit.spline_align_terrain;
                            entry.att.tangential = ev.object_edit.spline_tangential;
                            // own rotation is kept with "tangential" too (it only tilts the frame)
                            entry.att.rotation_y = ev.object_edit.rot;
                            entry.att.rotation_x = ev.object_edit.pitch;
                            entry.att.rotation_z = ev.object_edit.bank;
                            for (std::size_t ei = 0; ei < edit_spline_attachments.size(); ++ei) {
                                if (&entry == &edit_spline_attachments[ei]) {
                                    update_spline_attachment_entry_poses(ei,
                                                                       ev.object_edit.spline_tangential);
                                    break;
                                }
                            }
                        }
                    }
                    break;
                }
            }
            if (respawn_sa) {
                for (std::size_t ei = 0; ei < edit_spline_attachments.size(); ++ei) {
                    if (edit_spline_attachments[ei].att.instance_id != ev.object_edit.id) continue;
                    request_sa_entry_respawn(ei);
                    break;
                }
                refresh_editor_lists();
                const int want_id = ev.object_edit.id;
                selected_object = -1;
                for (std::size_t i = 0; i < edit_objects.size(); ++i) {
                    if (edit_objects[i].id != want_id) continue;
                    selected_object = static_cast<int>(i);
                    show_object_at(i);
                    break;
                }
                if (selected_object < 0) {
                    for (std::size_t ei = 0; ei < edit_spline_attachments.size(); ++ei) {
                        if (edit_spline_attachments[ei].att.instance_id != want_id) continue;
                        select_spline_attachment_entry(ei);
                        break;
                    }
                }
            }
        }
        handle_catalog_panel_events(ev);
        if (ev.open_spline_creator) {
            ui::SplineCreatorResult created{};
            std::optional<spline::SplineDefinition> initial;
            std::filesystem::path sli_path = panel.catalog_selected_sli_path() /* (not the object one: it is no .sli) */;
            if (sli_path.empty() && selected_spline >= 0 &&
                static_cast<std::size_t>(selected_spline) < edit_splines.size())
                sli_path = edit_splines[static_cast<std::size_t>(selected_spline)].sli_path;
            if (!sli_path.empty()) initial = spline::load_sli(sli_path);
            const HWND owner = glfwGetWin32Window(window);
            try {
            if (cfg.test_spline_creator) {
                const bool pass = ui::run_spline_creator_self_test(cfg.omsi_root, owner);
                cfg.spline_creator_test_ok = pass;
                panel.set_status(pass ? "Spline creator test PASS" : "Spline creator test FAIL");
                log::info(std::string("editor spline creator self-test ") + (pass ? "PASS" : "FAIL"));
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            } else {
                SplineCreatorCli cli{};
                cli.omsi_root = cfg.omsi_root;
                cli.open_sli = sli_path;
                const auto launched = launch_python_spline_creator(cli, owner);
                std::filesystem::path saved = launched.saved_path;
                bool ok = launched.started && !saved.empty();
        if (!launched.started) {
            log::warn("spline creator: Python no arrancó (el diálogo C++ ya no se usa)");
            panel.set_status(omsi::ui::i18n::tr_lit("Creador Python no arrancó — instalá python en PATH"));
            ok = false;
        }
                if (ok && !saved.empty()) {
                spline::invalidate_sli_cache(saved);
                auto normalize_catalog = [&](std::filesystem::path p) {
                    std::error_code ec;
                    p = std::filesystem::absolute(p, ec);
                    if (!cfg.omsi_root.empty()) {
                        const auto rel = std::filesystem::relative(p.lexically_normal(),
                                                                 cfg.omsi_root.lexically_normal(), ec);
                        if (!ec && !rel.empty() && rel.native().find(L"..") == std::wstring::npos)
                            return cfg.omsi_root / rel;
                    }
                    return p;
                };
                const auto npath = normalize_catalog(saved);
                bool dup = false;
                for (const auto& e : extra_catalog_sli) {
                    std::error_code ec;
                    if (e == npath || std::filesystem::equivalent(e, npath, ec)) {
                        dup = true;
                        break;
                    }
                }
                if (!dup) extra_catalog_sli.push_back(npath);
                refresh_editor_lists();
                sticky_sli_path = npath;
                panel.remember_catalog_path(sticky_sli_path);
                panel.set_status(omsi::ui::i18n::tr_lit("Spline creada: ") + omsi::path_utf8(npath.filename()));
                log::info("editor spline creator saved " + omsi::path_utf8(npath));
                }
            }
            } catch (...) {
                panel.set_status("Spline creator: error");
                log::error("editor spline creator exception");
            }
            glfwPollEvents();
        }
        {
            // "Colocar" for splines kept in wireframe by an edit: button, Enter in the viewport, or as
            // soon as the selection / tool moves on.
            static std::int32_t s_place_sel_id = -1;
            static int s_place_tool = -1;
            static bool s_enter_was = false;
            const std::int32_t sel_id =
                (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
                    ? edit_splines[static_cast<std::size_t>(selected_spline)].id
                    : -1;
            const int tool_now = static_cast<int>(ev.tool);
            const bool enter = glfwGetKey(window, GLFW_KEY_ENTER) == GLFW_PRESS ||
                               glfwGetKey(window, GLFW_KEY_KP_ENTER) == GLFW_PRESS;
            const bool enter_hit = enter && !s_enter_was && !ImGui::GetIO().WantTextInput;
            s_enter_was = enter;
            const bool moved_on = (sel_id != s_place_sel_id && s_place_sel_id != -1) ||
                                  (s_place_tool != -1 && tool_now != s_place_tool);
            const bool dragging = ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::GetIO().WantCaptureMouse;
            // the click that places / confirms in the 3D view (LMB released over the viewport) is "Colocar"
            static bool s_lmb_was = false;
            const bool lmb_now = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
            const bool placed_click = s_lmb_was && !lmb_now && !ImGui::GetIO().WantCaptureMouse;
            s_lmb_was = lmb_now;
            // Auto place: wireframe only while a value is actively being edited (panel field held / typed,
            // 3D drag, G/R/radius gizmo, group move). As soon as the edit ends and previews go quiet for a
            // moment, the final textured mesh is applied — no "Colocar" button needed.
            const bool editing_now =
                edit_mode != EditMode::None || group_grab_active || group_rotate_active || shift_s_move.active ||
                ImGui::IsAnyItemActive() || ImGui::IsAnyMouseDown() ||
                glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS ||
                glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
            const bool previews_quiet = glfwGetTime() - spline_last_preview_t > 0.25;
            const bool auto_place = !editing_now && previews_quiet;
            if ((!spline_pending_place.empty() || (!spline_preview_ids.empty() && auto_place)) &&
                (ev.spline_place_commit || enter_hit || placed_click || (moved_on && !dragging) || auto_place))
                commit_spline_place();
            s_place_sel_id = sel_id;
            s_place_tool = tool_now;
            panel.imgui_state().spline_pending_place = static_cast<int>(spline_pending_place.size());
        }
        if (ev.open_instance_map) {
            std::int32_t id = 0;
            float px = 0.f, py = 0.f;
            bool is_spline = false;
            bool ok = false;
            if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                id = o.id;
                // a [splineAttachement]'s repeats are objects of their own (their own ids): the block in the .map
                // is the attachment's, by its instance id
                if (const auto sa_it = spline_attach_obj_to_entry.find(o.id);
                    sa_it != spline_attach_obj_to_entry.end() && sa_it->second < edit_spline_attachments.size())
                    id = edit_spline_attachments[sa_it->second].att.instance_id;
                px = o.position.x;
                py = o.position.y;
                is_spline = false;
                ok = true;
            } else if (selected_spline >= 0 &&
                       static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                id = s.id;
                px = s.position.x;
                py = s.position.y;
                is_spline = true;
                ok = true;
            } else if (!group_sel_obj.empty()) {
                const int i = group_sel_obj.front();
                if (i >= 0 && static_cast<std::size_t>(i) < edit_objects.size()) {
                    const auto& o = edit_objects[static_cast<std::size_t>(i)];
                    id = o.id;
                    px = o.position.x;
                    py = o.position.y;
                    ok = true;
                }
            } else if (!group_sel_spl.empty()) {
                const int i = group_sel_spl.front();
                if (i >= 0 && static_cast<std::size_t>(i) < edit_splines.size()) {
                    const auto& s = edit_splines[static_cast<std::size_t>(i)];
                    id = s.id;
                    px = s.position.x;
                    py = s.position.y;
                    is_spline = true;
                    ok = true;
                }
            }
            // The block lives in the tile that lists the id: an [attachObj] child is written in its
            // parent's tile (its own XY can fall in a neighbour), a [splineAttachement] in its
            // spline's. Search by id first; XY only as a fallback.
            auto tile_owning_id = [&]() -> map::MapTileData* {
                if (id == 0) return nullptr;
                for (auto& t : world.tiles_mut()) {
                    if (is_spline) {
                        for (const auto& s : t.splines)
                            if (s.id == id) return &t;
                        continue;
                    }
                    for (const auto& a : t.attachments)
                        if (a.child_id == id) return &t;
                    for (const auto& sa : t.spline_attachments)
                        if (sa.instance_id == id) return &t;
                    for (const auto& o : t.objects)
                        if (o.id == id) return &t;
                }
                return nullptr;
            };
            map::MapTileData* owner_tile = ok ? tile_owning_id() : nullptr;
            if (!owner_tile && ok) owner_tile = find_tile_mut_xy(px, py);
            if (!ok) {
                panel.set_status(omsi::ui::i18n::tr_lit("Open .map: selecciona un .sco o .sli primero"));
            } else if (auto* tile = owner_tile) {
                if (!tile->path.empty()) {
                    std::filesystem::path open_path = tile->path;
                    std::filesystem::path read_fb = tile->path;
                    if (!view_only && cfg.workspace && !cfg.workspace->actual_dir.empty()) {
                        sync_tile_lists_only(*tile);
                        const auto overlay = map::workspace_overlay_write_path(*cfg.workspace, tile->path);
                        if (!overlay.empty()) {
                            std::error_code ec;
                            std::filesystem::create_directories(overlay.parent_path(), ec);
                            open_path = overlay;
                        }
                        read_fb = map::workspace_tile_map_for_read(
                            cfg.workspace ? &*cfg.workspace : nullptr, tile->path);
                        if (!map::write_tile_map_file(open_path, *tile, cfg.omsi_root, read_fb)) {
                            log::warn("Open .map: write snapshot failed path=" + omsi::path_utf8(open_path));
                            if (!std::filesystem::exists(open_path) && std::filesystem::exists(tile->path))
                                open_path = tile->path;
                        }
                    } else if (view_only) {
                        log::info("Open .map VIEW-ONLY read-only " + omsi::path_utf8(open_path));
                    } else {
                        log::warn("Open .map: skip write without workspace (would hit live)");
                    }
                    const int line = map::find_map_block_line(open_path, id, is_spline);
                    HWND owner = panel.hwnd() ? panel.hwnd() : glfwGetWin32Window(window);
                    const std::filesystem::path* write_root =
                        cfg.workspace && !cfg.workspace->actual_dir.empty() ? &cfg.workspace->actual_dir : nullptr;
                    ui::open_map_text_editor(owner, open_path, line > 0 ? line : 1, write_root);
                    if (line > 0) {
                        panel.set_status(omsi::ui::i18n::tr_lit("Open .map L") + std::to_string(line) + " id=" + std::to_string(id) +
                                         omsi::ui::i18n::tr_lit(" (memoria)"));
                    } else {
                        panel.set_status(omsi::ui::i18n::tr_lit("Open .map: abierto (memoria), id ") + std::to_string(id) +
                                         omsi::ui::i18n::tr_lit(" no hallado en bloque"));
                    }
                    log::info("editor open map (from memory) " + omsi::path_utf8(open_path) + " id=" +
                              std::to_string(id) + " line=" + std::to_string(line));
                } else {
                    panel.set_status(omsi::ui::i18n::tr_lit("Open .map: ruta de tile invalida"));
                }
            } else {
                panel.set_status(omsi::ui::i18n::tr_lit("Open .map: no hay tile para la seleccion"));
            }
        }
        // (by id: a node's arrows drive its spline also while the spline itself is not selected)
        int gp_idx = -1;
        if ((ev.spline_grad_preview || ev.spline_grad_preview_end) && ev.spline_edit.valid) {
            if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size() &&
                edit_splines[static_cast<std::size_t>(selected_spline)].id == ev.spline_edit.id)
                gp_idx = selected_spline;
            else
                for (std::size_t k = 0; k < edit_splines.size(); ++k)
                    if (edit_splines[k].id == ev.spline_edit.id) {
                        gp_idx = static_cast<int>(k);
                        break;
                    }
        }
        if (ev.spline_grad_preview && ev.spline_edit.valid && gp_idx >= 0) {
            static auto last_grad_preview = std::chrono::steady_clock::now();
            const auto nowgp = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(nowgp - last_grad_preview).count() >= 16) {
                last_grad_preview = nowgp;
                auto& s = edit_splines[static_cast<std::size_t>(gp_idx)];
                if (s.id == ev.spline_edit.id) {
                    ensure_grad_slider_undo(s.id);
                    s.position.x = ev.spline_edit.x;
                    s.position.y = ev.spline_edit.y;
                    s.position.z = ev.spline_edit.z;
                    s.heading_deg = std::fmod(ev.spline_edit.rot, 360.f);
                    if (s.heading_deg <= -360.f) s.heading_deg += 360.f;
                    s.skew_start = ev.spline_edit.skew_start;
                    s.skew_end = ev.spline_edit.skew_end;
                    s.length = (std::max)(0.01f, ev.spline_edit.length * spline_file_k(s));
                    s.radius = ev.spline_edit.radius * spline_file_k(s);
                    s.start_grad = (std::clamp)(ev.spline_edit.start_grad, -100.f, 100.f);
                    s.end_grad = (std::clamp)(ev.spline_edit.end_grad, -100.f, 100.f);
                    s.use_delta_height = ev.spline_edit.use_delta_h;
                    s.is_spline_h = ev.spline_edit.use_delta_h;
                    s.delta_height = ev.spline_edit.use_delta_h ? ev.spline_edit.delta_h : 0.f;
                    s.cant_start = ev.spline_edit.cant_start;
                    s.cant_end = ev.spline_edit.cant_end;
                    s.mirror = ev.spline_edit.mirror;
                    {
                        int al = ev.spline_edit.terrain_align;
                        if (al < 0) al = 0;
                        if (al > 4) al = 4;
                        const auto prev = s.terrain_align;
                        s.terrain_align = static_cast<std::uint8_t>(al);
                        if (prev != s.terrain_align) {
                            terrain_align_gpu_dirty = true;
                            if (auto* tile = find_tile_mut_xy(s.position.x, s.position.y)) {
                                auto path = tile->path;
                                if (cfg.workspace) {
                                    const auto wr = map::workspace_tile_map_for_read(&*cfg.workspace, path);
                                    if (!wr.empty()) path = wr;
                                }
                                (void)path; // (the tile is written with this on save / unload: patched on disk now, undo could not take it back)
                                mark_tile_dirty(tile->grid_x, tile->grid_y);
                            }
                        }
                    }
                    remesh_spline(s, true); // preview-only (light)
                    update_spline_panel_live(static_cast<std::size_t>(gp_idx));
                }
            }
        }
        if (ev.spline_grad_preview_end && ev.spline_edit.valid && gp_idx >= 0) {
            auto& s = edit_splines[static_cast<std::size_t>(gp_idx)];
            if (s.id == ev.spline_edit.id) {
                ensure_grad_slider_undo(s.id);
                s.position.x = ev.spline_edit.x;
                s.position.y = ev.spline_edit.y;
                s.position.z = ev.spline_edit.z;
                s.heading_deg = std::fmod(ev.spline_edit.rot, 360.f);
                if (s.heading_deg <= -360.f) s.heading_deg += 360.f;
                s.skew_start = ev.spline_edit.skew_start;
                s.skew_end = ev.spline_edit.skew_end;
                s.length = (std::max)(0.01f, ev.spline_edit.length * spline_file_k(s));
                s.radius = ev.spline_edit.radius * spline_file_k(s);
                s.start_grad = (std::clamp)(ev.spline_edit.start_grad, -100.f, 100.f);
                s.end_grad = (std::clamp)(ev.spline_edit.end_grad, -100.f, 100.f);
                s.use_delta_height = ev.spline_edit.use_delta_h;
                s.is_spline_h = ev.spline_edit.use_delta_h;
                s.delta_height = ev.spline_edit.use_delta_h ? ev.spline_edit.delta_h : 0.f;
                s.cant_start = ev.spline_edit.cant_start;
                s.cant_end = ev.spline_edit.cant_end;
                s.mirror = ev.spline_edit.mirror;
                    {
                        int al = ev.spline_edit.terrain_align;
                        if (al < 0) al = 0;
                        if (al > 4) al = 4;
                        const auto prev = s.terrain_align;
                        s.terrain_align = static_cast<std::uint8_t>(al);
                        if (prev != s.terrain_align) {
                            terrain_align_gpu_dirty = true;
                            if (auto* tile = find_tile_mut_xy(s.position.x, s.position.y)) {
                                auto path = tile->path;
                                if (cfg.workspace) {
                                    const auto wr = map::workspace_tile_map_for_read(&*cfg.workspace, path);
                                    if (!wr.empty()) path = wr;
                                }
                                (void)path; // (the tile is written with this on save / unload: patched on disk now, undo could not take it back)
                                mark_tile_dirty(tile->grid_x, tile->grid_y);
                            }
                        }
                    }
                end_in_mesh_apply(s);
                remesh_spline(s, false); // full textured commit
                upsert_transient_spline(s);
                persist_editor_xy(s.position.x, s.position.y);
                update_spline_panel_live(static_cast<std::size_t>(gp_idx));
            }
        }
        if (ev.apply_spline_mirror_only) {
            std::vector<int> targets = group_sel_spl;
            if (selected_spline >= 0 &&
                static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                if (std::find(targets.begin(), targets.end(), selected_spline) == targets.end())
                    targets.push_back(selected_spline);
            }
            if (targets.size() < 2) {
                panel.set_status(omsi::ui::i18n::tr_lit("Mirror grupal: seleccioná 2+ splines (Shift/Ctrl o multi-select)"));
            } else {
                push_undo("spline_mirror_group");
                int changed = 0;
                for (int gi : targets) {
                    if (gi < 0 || static_cast<std::size_t>(gi) >= edit_splines.size()) continue;
                    auto& s = edit_splines[static_cast<std::size_t>(gi)];
                    s.mirror = !s.mirror;
                    remesh_spline(s);
                    upsert_transient_spline(s);
                    persist_editor_xy(s.position.x, s.position.y);
                    ++changed;
                }
                if (selected_spline >= 0 &&
                    static_cast<std::size_t>(selected_spline) < edit_splines.size())
                    update_spline_panel_live(static_cast<std::size_t>(selected_spline));
                panel.set_status(omsi::ui::i18n::tr_lit("Mirror grupal invertido en ") + std::to_string(changed) + " splines");
            }
        } else if (ev.apply_spline && ev.spline_edit.valid) {
            // Coalesce: only push_undo when arm_undo is set (first frame of a drag /
            // arrow click). Subsequent frames of the same drag fire without arm.
            if (ev.undo_before_spline)
                push_undo("spline_panel_edit");
            {
                for (auto& s : edit_splines) {
                    if (s.id != ev.spline_edit.id) continue;
                    s.position.x = ev.spline_edit.x;
                    s.position.y = ev.spline_edit.y;
                    s.position.z = ev.spline_edit.z;
                    s.heading_deg = std::fmod(ev.spline_edit.rot, 360.f);
                    if (s.heading_deg <= -360.f) s.heading_deg += 360.f;
                    s.skew_start = ev.spline_edit.skew_start;
                    s.skew_end = ev.spline_edit.skew_end;
                    const float len_before = s.length;
                    s.length = (std::max)(0.f, ev.spline_edit.length * spline_file_k(s));
                    s.radius = ev.spline_edit.radius * spline_file_k(s);
                    s.start_grad = (std::clamp)(ev.spline_edit.start_grad, -100.f, 100.f);
                    s.end_grad = (std::clamp)(ev.spline_edit.end_grad, -100.f, 100.f);
                    s.use_delta_height = ev.spline_edit.use_delta_h;
                    s.is_spline_h = ev.spline_edit.use_delta_h;
                    if (ev.spline_edit.use_delta_h) {
                        s.delta_height = ev.spline_edit.delta_h;
                    } else {
                        s.delta_height = 0.f;
                    }
                    s.cant_start = ev.spline_edit.cant_start;
                    s.cant_end = ev.spline_edit.cant_end;
                    s.mirror = ev.spline_edit.mirror;
                    {
                        int al = ev.spline_edit.terrain_align;
                        if (al < 0) al = 0;
                        if (al > 4) al = 4;
                        const auto prev = s.terrain_align;
                        s.terrain_align = static_cast<std::uint8_t>(al);
                        if (prev != s.terrain_align) {
                            terrain_align_gpu_dirty = true;
                            if (auto* tile = find_tile_mut_xy(s.position.x, s.position.y)) {
                                auto path = tile->path;
                                if (cfg.workspace) {
                                    const auto wr = map::workspace_tile_map_for_read(&*cfg.workspace, path);
                                    if (!wr.empty()) path = wr;
                                }
                                (void)path; // (the tile is written with this on save / unload: patched on disk now, undo could not take it back)
                                mark_tile_dirty(tile->grid_x, tile->grid_y);
                            }
                        }
                    }
                    if (std::fabs(s.length - len_before) > 1.e-4f) {
                        // a new length typed in: the heights follow at once ("Alinear a la spline de abajo" on a
                        // road / "Apoyar final sobre 3D") - they only caught up on the next move before
                        bool laid = false;
                        if (panel.imgui_state().conform_enabled) {
                            const auto e0 = spline::evaluate_spline(s, 0.f, 0.f, 0.f, std::nullopt, false);
                            if (const auto ti = conform_top_for(s)) {
                                ConformScene sc;
                                sc.excl_id = s.id;
                                sc.excl_set = s.set_id;
                                conform_scene_fill(sc, e0.x, e0.y, s.length + 20.f);
                                auto opt = conform_opts_ui();
                                opt.same_start = opt.to_end = false;
                                map::SplineInst t = s;
                                if (!sc.list.empty() && omsi::editor::conform_single(t, *ti, e0.x, e0.y, sc.w, opt, nullptr)) {
                                    t.length = s.length;
                                    s = t;
                                    laid = true;
                                }
                            }
                        }
                        if (!laid) rest_live_apply(s);
                    }
                    remesh_spline(s);
                    upsert_transient_spline(s);
                    persist_editor_xy(s.position.x, s.position.y);
                    if (std::fabs(s.length - len_before) > 1.e-4f && selected_spline >= 0 &&
                        static_cast<std::size_t>(selected_spline) < edit_splines.size() &&
                        edit_splines[static_cast<std::size_t>(selected_spline)].id == s.id)
                        update_spline_panel_live(static_cast<std::size_t>(selected_spline));
                    break;
                }
            }
        }

        {
            // 1 Objetos, 2 Splines, 3 Terreno, 4 Trafico, 5 Tracks (the mesh editor keeps 1/2/3 = verts/edges/faces).
            // Alt+1 / Alt+2: camera to the map's first / second entrypoint (was plain 1 / 2).
            static bool s_num_was[5] = {false, false, false, false, false};
            const bool alt_k = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
            const bool ctrl_k = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            static const ui::EditorTool kNumTool[5] = {ui::EditorTool::Object, ui::EditorTool::Spline, ui::EditorTool::Terrain,
                                                        ui::EditorTool::TrafficRules, ui::EditorTool::TracksTrips};
            for (int k = 0; k < 5; ++k) {
                const bool down = editor_keys_live && glfwGetKey(window, GLFW_KEY_1 + k) == GLFW_PRESS;
                const bool edge = down && !s_num_was[k];
                s_num_was[k] = down;
                if (!edge || typing_ui || edit_mode == EditMode::Mesh || ctrl_k) continue;
                if (alt_k) {
                    if (k < 2 && static_cast<std::size_t>(k) < cfg.global.entrypoints.size())
                        teleport_camera_to_entrypoint(cfg.global.entrypoints[static_cast<std::size_t>(k)]);
                    continue;
                }
                if (edit_mode != EditMode::None || sco_path_edit.active) continue; // not in the middle of an edit
                panel.queue_imgui_tool_tab(static_cast<int>(kNumTool[k]));
            }
        }

        main_watchdog.mark("M.after_dispatch");
        editor_subphase_watch.emplace(main_watchdog.phase("camera_input_and_tile_follow"));
        int w = 0, h = 0;
        glfwGetFramebufferSize(window, &w, &h);
        if (w > 0 && h > 0 && (w != fbw || h != fbh)) {
            renderer.resize(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h));
            fbw = w;
            fbh = h;
        }

        const bool over_ui_cam = over_ui;
        input::LunaCamera::ensure_scroll_callback(window);
        {
            // A right / middle press that starts over the UI (right click on a field for its step menu, a
            // scrollbar...) is the UI's until it is let go: it used to turn the camera too. A drag that starts in
            // the 3D view keeps going over the panels as before.
            static bool cam_btn_was = false, cam_btn_ui = false;
            // (the left button too: in the bus views a left drag turns the camera, and a click on a field of the
            //  bus editor or a drag of its values turned the view with it)
            const bool cam_btn = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS ||
                                 glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS ||
                                 glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
            if (!cam_btn) cam_btn_ui = false;
            else if (!cam_btn_was && over_ui_cam) cam_btn_ui = true;
            cam_btn_was = cam_btn;
            camera.suppress_pointer = mesh_edit.uv_canvas_hov || cam_btn_ui || bus_ed_owns_lmb; // (bus editor gizmo / marks)
        }
        camera.suppress_keys = panel.keyboard_captured() || bus_drive_active;
        // BeamNG free flight (F11): Alt+LMB orbits around the selection mid point.
        camera.has_fly_pivot = false;
        if (camera.fly_mode) {
            if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                const auto& fo = edit_objects[static_cast<std::size_t>(selected_object)];
                camera.fly_pivot_x = fo.position.x;
                camera.fly_pivot_y = fo.position.y;
                camera.fly_pivot_z = fo.position.z;
                camera.has_fly_pivot = true;
            } else if (selected_spline >= 0 &&
                       static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                const auto& fs = edit_splines[static_cast<std::size_t>(selected_spline)];
                const auto fmid = spline::evaluate_spline(fs, fs.length * 0.5f);
                camera.fly_pivot_x = fmid.x;
                camera.fly_pivot_y = fmid.y;
                camera.fly_pivot_z = fmid.z;
                camera.has_fly_pivot = true;
            }
        }
        // Editor-wide: no wheel zoom (RMB drag zooms). Wheel only sizes circle brush / aerosol / mesh.
        {
            float wheel = input::LunaCamera::take_scroll_wheel_delta();
            if (camera.fly_mode) {
                // Free flight owns the wheel (speed with RMB, dolly without); brush size is untouched.
                if (!over_ui_cam && !mesh_edit.uv_canvas_hov && std::fabs(wheel) > 0.01f)
                    camera.add_fly_wheel(wheel);
            } else if (!over_ui_cam && !mesh_edit.uv_canvas_hov && std::fabs(wheel) > 0.01f) {
                auto& spw = panel.imgui_state();
                if (edit_mode == EditMode::Mesh && (mesh_edit.circle_sel || mesh_edit.loopcut_on)) {
                    mesh_edit.circle_r *= wheel > 0.f ? 1.12f : (1.f / 1.12f);
                    if (mesh_edit.circle_r < 4.f) mesh_edit.circle_r = 4.f;
                    if (mesh_edit.circle_r > 400.f) mesh_edit.circle_r = 400.f;
                } else if (spw.spray_enabled && !spw.spray_pick_mode) {
                    spw.spray_radius *= wheel > 0.f ? 1.12f : (1.f / 1.12f);
                    if (spw.spray_radius < 0.25f) spw.spray_radius = 0.25f;
                    if (spw.spray_radius > 100.f) spw.spray_radius = 100.f;
                } else if (marquee.phase == MarqueePhase::Select && sel_shape == SelShapeMode::Circle) {
                    sel_circle_r *= wheel > 0.f ? 1.12f : (1.f / 1.12f);
                    if (sel_circle_r < 8.f) sel_circle_r = 8.f;
                    if (sel_circle_r > 720.f) sel_circle_r = 720.f;
                }
            }
        }
        // Test hook: OMSI_TEST_SPAWN_BUS=<.bus path> spawns that bus once the map is up (frame 120) and
        // blows the horn for 3 s, so sound/engine can be checked from the log without the UI.
        {
            static int test_frame = 0;
            static const char* test_bus = std::getenv("OMSI_TEST_SPAWN_BUS");
            if (test_bus && *test_bus) {
                ++test_frame;
                // Performance drive (OMSI_PERF_DRIVE=<seconds>): from the moment the bus drives itself,
                // every frame time; each 10 s the window's average fps, 1 % / 0.1 % lows (average of the
                // worst frames), worst frame and frames over 16.7 / 33 ms with where the bus is; at the end
                // the whole run's, then the editor closes.
                static const char* perf_env = std::getenv("OMSI_PERF_DRIVE");
                if (perf_env && *perf_env && omsi_bus && autopilot.on) {
                    static const double perf_dur = (std::max)(30.0, std::atof(perf_env));
                    static double perf_t0 = -1.0, perf_win_t = 0.0;
                    static std::vector<float> perf_all, perf_win;
                    const double now_p = glfwGetTime();
                    auto perf_stats = [](std::vector<float> v, const char* tag, double t, float x, float y, float kmh) {
                        if (v.empty()) return;
                        double sum = 0.0;
                        int o16 = 0, o33 = 0;
                        for (float f : v) {
                            sum += f;
                            o16 += f > 16.7f;
                            o33 += f > 33.4f;
                        }
                        std::sort(v.begin(), v.end(), std::greater<float>());
                        auto low = [&](double frac) {
                            const std::size_t n = (std::max)(std::size_t{1}, static_cast<std::size_t>(v.size() * frac));
                            double s2 = 0.0;
                            for (std::size_t i = 0; i < n; ++i) s2 += v[i];
                            return 1000.0 / (s2 / static_cast<double>(n));
                        };
                        char line[320];
                        std::snprintf(line, sizeof(line),
                                      "PERFDRIVE %s t=%.0fs frames=%zu avg_fps=%.1f low1=%.1f low01=%.1f worst_ms=%.1f "
                                      "over16=%d over33=%d pos=(%.0f,%.0f) v=%.0fkmh",
                                      tag, t, v.size(), 1000.0 * static_cast<double>(v.size()) / sum, low(0.01), low(0.001),
                                      static_cast<double>(v.front()), o16, o33, static_cast<double>(x), static_cast<double>(y),
                                      static_cast<double>(kmh));
                        log::info(line);
                    };
                    static bool perf_vsync_was = false;
                    if (perf_t0 < 0.0) {
                        // uncapped while measuring (the saved vsync choice comes back before the editor closes)
                        perf_vsync_was = renderer.vsync();
                        renderer.set_vsync(false);
                        perf_t0 = perf_win_t = now_p;
                        log::info("PERFDRIVE start duration=" + std::to_string(static_cast<int>(perf_dur)) + "s");
                    } else {
                        // (from the start of one picture to the next: taken here, in the middle of the work, it went up
                        //  and down with what came before it in each)
                        const float ms = static_cast<float>(g_editor_frame_wall_ms);
                        perf_all.push_back(ms);
                        perf_win.push_back(ms);
                        OoStatus pst{};
                        if (omsi_bus->oo) oo_status(omsi_bus->oo, &pst);
                        if (now_p - perf_win_t >= 10.0) {
                            perf_stats(perf_win, "win", now_p - perf_t0, omsi_bus->x, omsi_bus->y, pst.speed_kmh);
                            perf_win.clear();
                            perf_win_t = now_p;
                        }
                        if (now_p - perf_t0 >= perf_dur) {
                            perf_stats(perf_all, "TOTAL", now_p - perf_t0, omsi_bus->x, omsi_bus->y, pst.speed_kmh);
                            renderer.set_vsync(perf_vsync_was);
                            glfwSetWindowShouldClose(window, GLFW_TRUE);
                        }
                    }
                }
                static const bool test_autopilot = std::getenv("OMSI_TEST_AUTOPILOT") != nullptr;
                if (test_frame == 118 && test_autopilot) {
                    // the longest spline near the camera: the bus starts on it and follows the chain
                    int best = -1;
                    float best_len = 0.f;
                    for (std::size_t i = 0; i < edit_splines.size(); ++i) {
                        const auto& sp = edit_splines[i];
                        if (std::hypot(sp.position.x - camera.target_x, sp.position.y - camera.target_y) > 400.f) continue;
                        // a road: a vehicle lane ([path] typ 0) running forward
                        const auto def = spline::load_sli_shared(sp.sli_path);
                        if (!def) continue;
                        bool road = false;
                        for (const auto& pth : def->paths)
                            if (pth.typ == 0 && pth.direction == 0) {
                                road = true;
                                autopilot.lateral_pending = pth.lateral;
                            }
                        if (!road) continue;
                        if (sp.length > best_len) {
                            best_len = sp.length;
                            best = static_cast<int>(i);
                        }
                    }
                    if (best >= 0) {
                        selected_spline = best;
                        autopilot.on = true;
                        autopilot.spline = best;
                        autopilot.forward = true;
                        autopilot.lateral = autopilot.lateral_pending;
                        log::info("autopilot: lane at lateral " + std::to_string(autopilot.lateral) + " m");
                        log::info("autopilot: start on spline id " + std::to_string(edit_splines[best].id) + " length " +
                                  std::to_string(best_len) + " m (of " + std::to_string(edit_splines.size()) + ")");
                    } else {
                        log::warn("autopilot: no spline near the camera");
                    }
                }
                static const char* test_track = std::getenv("OMSI_TEST_TRACK");
                if (test_frame == 118 && test_track && *test_track) {
                    auto& tm = omsi::tt::global_tt_man();
                    tm.ensure_loaded_now(cfg.global.root);
                    const auto& tracks = tm.data.tracks;
                    int pick = -1;
                    for (std::size_t i = 0; i < tracks.size(); ++i)
                        if (tracks[i].name == test_track) pick = static_cast<int>(i);
                    std::size_t start_entry = 0;
                    if (pick < 0) {
                        // the track running closest to the camera, from the entry there
                        std::vector<std::array<float, 3>> pts;
                        float best = 1e9f;
                        // bus routes only: tracks some trip runs on (not AI aircraft / tram tracks)
                        std::unordered_set<std::string> used;
                        for (const auto& trp : tm.data.trips) {
                            std::string n = trp.track_name;
                            for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                            used.insert(n);
                        }
                        for (std::size_t i = 0; i < tracks.size(); ++i)
                            for (std::size_t k = 0; k + 3 < tracks[i].entries.size(); ++k) {
                                std::string tn = tracks[i].name;
                                for (auto& c : tn) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                                if (!used.empty() && !used.count(tn)) break;
                                if (!track_entry_points(tracks[i].entries[k], nullptr, pts) || pts.empty()) continue;
                                const float d = std::hypot(pts[0][0] - camera.target_x, pts[0][1] - camera.target_y);
                                if (d < best) {
                                    best = d;
                                    pick = static_cast<int>(i);
                                    start_entry = k;
                                }
                            }
                    }
                    log::info("track test: " + std::to_string(tracks.size()) + " tracks, picked " +
                              (pick >= 0 ? tracks[static_cast<std::size_t>(pick)].name : std::string("none")));
                    if (pick >= 0) {
                        autopilot = BusAutopilot{};
                        autopilot.on = true;
                        autopilot.track = pick;
                        autopilot.next_entry = start_entry;
                        extend_route();
                        if (autopilot.route.size() >= 2) {
                            const auto& a0 = autopilot.route[0];
                            const auto& a1 = autopilot.route[(std::min)(autopilot.route.size() - 1, std::size_t{4})];
                            bus_spawn_at = std::array<float, 3>{a0[0], a0[1],
                                                                std::atan2(a1[0] - a0[0], a1[1] - a0[1]) * 57.2957795f};
                        }
                        log::info("track test: route " + std::to_string(autopilot.route.size()) + " points from " +
                                  std::to_string(autopilot.next_entry) + "/" +
                                  std::to_string(tracks[static_cast<std::size_t>(pick)].entries.size()) + " entries");
                    }
                }
                static const char* test_trip = std::getenv("OMSI_TEST_TRIP");
                static int trip_phase = 0; // 0 pick, 1 streaming the first stop, 2 spawned, 3 driving
                static int trip_track = -1; // the trip's own track (.ttr): the route it drives
                static float trip_wait = 0.f;
                if (test_trip && *test_trip) {
                    if (trip_phase == 0 && test_frame >= 100) {
                        auto& tm = omsi::tt::global_tt_man();
                        tm.ensure_loaded_now(cfg.global.root);
                        // a trip by name, else the longest: its track's length (the saved path lengths; the
                        // entry count where none were saved), more stops on a tie - the hardest drive of the map
                        std::size_t pick = 0;
                        double most = -1.0;
                        bool named = false;
                        for (std::size_t i = 0; i < tm.data.trips.size() && !named; ++i) {
                            const auto& tr = tm.data.trips[i];
                            if (tr.name == test_trip) {
                                pick = i;
                                named = true;
                                break;
                            }
                            double len = 0.0;
                            int ti = tr.track_index;
                            if (ti == omsi::tt::Trip::kUnresolved) ti = tm.find_track_by_name(tr.track_name);
                            if (ti >= 0 && ti < static_cast<int>(tm.data.tracks.size())) {
                                const auto& trk = tm.data.tracks[static_cast<std::size_t>(ti)];
                                for (const auto& e : trk.entries) len += e.length > 0.f ? e.length : 25.0;
                            }
                            const double score = len + static_cast<double>(tr.stations.size()) * 1e-3;
                            if (score > most) {
                                most = score;
                                pick = i;
                            }
                        }
                        if (!named && pick < tm.data.trips.size())
                            log::info("trip test: longest trip '" + tm.data.trips[pick].name + "', track ~" +
                                      std::to_string(static_cast<int>(most)) + " m");
                        if (pick < tm.data.trips.size()) {
                            const auto& tr = tm.data.trips[pick];
                            trip_track = tr.track_index;
                            if (trip_track == omsi::tt::Trip::kUnresolved) trip_track = tm.find_track_by_name(tr.track_name);
                            if (trip_track >= static_cast<int>(tm.data.tracks.size())) trip_track = -1;
                        }
                        if (trip_load(pick)) {
                            std::array<float, 3> p0{};
                            bool exact = false;
                            if (trip_stop_position(ai_trip.stops[0], p0, exact)) {
                                camera.target_x = p0[0];
                                camera.target_y = p0[1];
                                (void)maybe_stream_follow(p0[0], p0[1], 40.f);
                            }
                            log::info("trip test: '" + ai_trip.name + "' " + std::to_string(ai_trip.stops.size()) +
                                      " stops, first '" + ai_trip.stops[0].name + "' tile " + std::to_string(ai_trip.stops[0].tile) +
                                      (exact ? " (loaded)" : " (streaming)"));
                            trip_phase = 1;
                        } else {
                            log::warn("trip test: no trip");
                            trip_phase = 99;
                        }
                    }
                    if (trip_phase == 1) {
                        trip_wait += script_dt;
                        std::array<float, 3> p0{};
                        bool exact = false;
                        (void)trip_stop_position(ai_trip.stops[0], p0, exact);
                        if (!exact) (void)maybe_stream_follow(p0[0], p0[1], 40.f);
                        if (((exact && !stream_busy()) || trip_wait > 90.f) && trip_track >= 0) {
                            // the trip's track: the bus drives the timetable's own path list end to end (a
                            // search over the loaded lanes found no way to stops still streaming in)
                            autopilot = BusAutopilot{};
                            autopilot.on = true;
                            autopilot.track = trip_track;
                            autopilot.next_entry = 0;
                            extend_route();
                            if (autopilot.route.size() >= 2) {
                                const auto& a0 = autopilot.route[0];
                                const auto& a1 = autopilot.route[(std::min)(autopilot.route.size() - 1, std::size_t{4})];
                                bus_spawn_at = std::array<float, 3>{a0[0], a0[1],
                                                                    std::atan2(a1[0] - a0[0], a1[1] - a0[1]) * 57.2957795f};
                                log::info("trip test: driving its track '" +
                                          omsi::tt::global_tt_man().data.tracks[static_cast<std::size_t>(trip_track)].name +
                                          "', " + std::to_string(autopilot.route.size()) + " route points so far");
                                request_spawn_omsi_bus(test_bus);
                                trip_phase = 4;
                            } else {
                                autopilot = BusAutopilot{};
                                trip_track = -1; // (nothing of it resolved: the lane search below)
                            }
                        }
                        if (trip_phase == 1 && ((exact && !stream_busy()) || trip_wait > 90.f)) {
                            ai_build(p0[0], p0[1]);
                            std::size_t pt = 0;
                            float bestd = 1e9f;
                            AiLane lane{};
                            for (std::size_t i = 0; i < ai_net.paths.size(); ++i)
                                for (std::size_t k = 0; k + 2 < ai_net.paths[i].pts.size(); ++k) {
                                    const auto& q = ai_net.paths[i].pts[k];
                                    const float d = std::hypot(q[0] - p0[0], q[1] - p0[1]);
                                    if (d < bestd && ai_net.paths[i].dir != 2) {
                                        bestd = d;
                                        lane = AiLane{static_cast<int>(i), ai_net.paths[i].dir == 1};
                                        pt = k;
                                    }
                                }
                            if (lane.path >= 0) {
                                const auto& pts = ai_net.paths[static_cast<std::size_t>(lane.path)].pts;
                                const auto& a = pts[pt];
                                const auto& c = pts[lane.rev ? (pt > 0 ? pt - 1 : 0) : pt + 1];
                                bus_spawn_at = std::array<float, 3>{a[0], a[1], std::atan2(c[0] - a[0], c[1] - a[1]) * 57.2957795f};
                                log::info("trip test: spawning at the first stop's lane, " + std::to_string(bestd) +
                                          " m from it, after " + std::to_string(trip_wait) + " s");
                            }
                            request_spawn_omsi_bus(test_bus);
                            ai_trip.next = 1; // the bus starts at the first stop
                            trip_phase = 2;
                        }
                    }
                    if (trip_phase == 2 && omsi_bus && omsi_bus->oo && omsi_bus->age > 12.f) {
                        autopilot = BusAutopilot{};
                        autopilot.on = true;
                        autopilot.ai = true;
                        autopilot.t = 100.f;
                        bus_ai_paths_visible = true;
                        (void)trip_route(*omsi_bus);
                        trip_phase = 3;
                    }
                }
                // OMSI_TEST_BUS_TRIGGERS="kw_scheinwerfer_toggle,..." - pressed once on the test bus after 10 s,
                // released half a second later (lights on for the night shots)
                {
                    static const char* trig_env = std::getenv("OMSI_TEST_BUS_TRIGGERS");
                    static int trig_stage = 0;
                    if (trig_env && *trig_env && omsi_bus && omsi_bus->oo && trig_stage < 2 &&
                        omsi_bus->age > (trig_stage == 0 ? 10.f : 10.5f)) {
                        std::string all(trig_env);
                        std::size_t p0 = 0;
                        while (p0 <= all.size()) {
                            auto e = all.find(',', p0);
                            if (e == std::string::npos) e = all.size();
                            const std::string tk = all.substr(p0, e - p0);
                            if (!tk.empty()) {
                                oo_key(omsi_bus->oo, tk.c_str(), trig_stage == 0 ? 1 : 0);
                                if (trig_stage == 0) log::info("test hook: bus trigger " + tk);
                            }
                            p0 = e + 1;
                        }
                        ++trig_stage;
                    }
                }
                static const bool test_ai = std::getenv("OMSI_TEST_AI") != nullptr;
                if (test_ai && omsi_bus && omsi_bus->oo && !autopilot.on && omsi_bus->age > 12.f) {
                    if (ai_start(*omsi_bus)) {
                        autopilot = BusAutopilot{};
                        autopilot.on = true;
                        autopilot.ai = true;
                        autopilot.t = 100.f;
                        bus_ai_paths_visible = true;
                        log::info("test hook: AI driving on");
                    }
                }
                // FEDITOR_TEST_BUS_LAB="buses,drop,road": so many more buses, the bus dropped from that many metres (12 s after
                // it came), the road under it raised that much (18 s) - what its springs and its height did goes to the log
                {
                    static const char* lab = std::getenv("FEDITOR_TEST_BUS_LAB");
                    static float lv[3]{}, worst = 0.f, lift = 0.f, t_log = 0.f, z_was = 0.f;
                    static int stage = 0;
                    if (lab && *lab && omsi_bus && omsi_bus->oo) {
                        auto& b = *omsi_bus;
                        if (stage == 0 && std::sscanf(lab, "%f,%f,%f", &lv[0], &lv[1], &lv[2]) == 3) stage = 1;
                        for (int w = 0; w < bus_susp_n(b) && stage >= 2; ++w) worst = (std::max)(worst, b.susp_c[w] - b.susp_off - bus_susp_max(b, w));
                        lift = (std::max)(lift, b.susp_off);
                        if (stage == 1 && b.age > 12.f) {
                            stage = 2;
                            z_was = b.z;
                            if (lv[1] > 0.f) oo_teleport(b.oo, b.x, b.y, b.z + lv[1], b.heading_deg);
                        } else if (stage == 2 && b.age > 18.f) {
                            stage = 3;
                            log::info("bus lab: after a fall of " + std::to_string(lv[1]) + " m a shown wheel went at most " +
                                      std::to_string(worst * 1000.f) + " mm past its stop, body lifted " + std::to_string(lift * 1000.f) +
                                      " mm; z " + std::to_string(z_was) + " -> " + std::to_string(b.z));
                            z_was = b.z;
                            if (lv[2] != 0.f)
                                for (auto& s : edit_splines)
                                    if (std::fabs(s.position.x - b.x) < 60.f + s.length && std::fabs(s.position.y - b.y) < 60.f + s.length) s.position.z += lv[2];
                        } else if (stage == 3 && b.age > 23.f) {
                            stage = 4;
                            log::info("bus lab: road raised " + std::to_string(lv[2]) + " m: z " + std::to_string(z_was) + " -> " + std::to_string(b.z));
                        } else if (stage >= 4 && stage < 4 + static_cast<int>(lv[0]) && !pending_bus_spawn) {
                            ++stage;
                            bus_spawn_keep_next = true;
                            request_spawn_omsi_bus(test_bus);
                        }
                        t_log += script_dt;
                        if (t_log > 5.f) {
                            t_log = 0.f;
                            std::string t = "bus lab: buses on the map " + std::to_string(parked_buses.size() + 1);
                            for (const auto& q : parked_buses) t += " (" + std::to_string(q->x) + "," + std::to_string(q->y) + "," + std::to_string(q->z) + ")";
                            log::info(t);
                        }
                    }
                }
                if (test_frame == 120 && !omsi_bus && !(test_trip && *test_trip)) {
                    request_spawn_omsi_bus(test_bus);
                    if (const char* probe = std::getenv("OMSI_TEST_AUDIO_PROBE"); probe && *probe && omsi_bus && omsi_bus->oo)
                        oo_audio_probe(25.f, probe);
                }

                // after the spawn: horn at 2 s, then (once the auto-start had time) brake, D, throttle
                static auto spawn_t = std::chrono::steady_clock::time_point{};
                static int step = 0;
                if (omsi_bus && step == 0) {
                    spawn_t = std::chrono::steady_clock::now();
                    step = 1;
                }
                if (omsi_bus && step > 0 && !std::getenv("FEDITOR_STORY_HERE") && !std::getenv("FEDITOR_PHONE") && !std::getenv("FEDITOR_STORY_TOUR") && !test_autopilot && !(test_track && *test_track) && !test_ai && !(test_trip && *test_trip)) {
                    const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - spawn_t).count();
                    const struct { float at; const char* action; bool down; } seq[] = {
                        {2.f, "horn", true},     {3.f, "horn", false},          {22.f, "brake", true},
                        {22.5f, "automatic_D", true}, {22.7f, "automatic_D", false}, {23.5f, "brake", false},
                        {23.6f, "throttle", true}, {38.f, "throttle", false}};
                    if (step <= static_cast<int>(std::size(seq)) && t >= seq[step - 1].at) {
                        log::info(std::string("test hook: ") + seq[step - 1].action + (seq[step - 1].down ? " down" : " up"));
                        bus_key(*omsi_bus, seq[step - 1].action, seq[step - 1].down);
                        ++step;
                    }
                }
            }
        }
        // Panel lists: deferred while a bus exists, rebuilt once when it is gone and streaming is idle.
        editor_lists_defer = omsi_bus != nullptr;
        if (!editor_lists_defer && editor_lists_dirty && stream_phase == StreamPhase::Idle) refresh_editor_lists();
        pump_editor_lists(0.7, false);
        pad_frame(static_cast<float>(script_raw_dt)); // (mod_controllers: before the bus's tick and the camera's)
        if (!sim_paused) traffic_sound_frame(script_dt);
        if (!omsi_bus && !(play_shared.menu && sim_paused)) {
            {
                auto _pb = frame_profiler.scope(MapEditorFrameProfiler::BusTick);
                tick_omsi_bus(script_dt); // (a bus being read on a worker is put up here once it is ready)
            }
            auto _w_ai = omsi::MainThreadWatchdog::active_scope("ai_traffic");
            {
                auto _pa = frame_profiler.scope(MapEditorFrameProfiler::AiTraffic);
                ai_traffic_frame(script_dt); // AI traffic also without a bus of your own
            }
            auto _pp = frame_profiler.scope(MapEditorFrameProfiler::ParkedCars);
            parked_frame();
        } else if (sim_paused) {
            // the drive pause (P / Shift+F7): the bus, the traffic and the parked cars stand still - nothing ticks;
            // in the cab the view still turns (the bus's camera from its pose as it stopped)
            if (bus_drive_active) {
                bus_camera_keys();
                apply_bus_camera(*omsi_bus);
            }
        } else {
            static double bus_ms_sum = 0.0, bus_ms_max = 0.0, bus_win = 0.0;
            static double bus_raw_was = 0.0, bus_raw_jump = 0.0, bus_dt_was = 0.0, bus_dt_jump = 0.0; // (from frame to frame)
            static int bus_n = 0;
            const auto bt0 = std::chrono::steady_clock::now();
            {
                auto _pb = frame_profiler.scope(MapEditorFrameProfiler::BusTick);
                tick_omsi_bus(script_dt);
            }
            {
                auto _w_ai = omsi::MainThreadWatchdog::active_scope("ai_traffic");
                {
                    auto _pa = frame_profiler.scope(MapEditorFrameProfiler::AiTraffic);
                    ai_traffic_frame(script_dt);
                }
                auto _pp = frame_profiler.scope(MapEditorFrameProfiler::ParkedCars);
                parked_frame();
            }
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bt0).count();
            bus_ms_sum += ms;
            bus_ms_max = (std::max)(bus_ms_max, ms);
            ++bus_n;
            bus_win += script_dt;
            bus_raw_jump += std::fabs(script_raw_dt - bus_raw_was);
            bus_dt_jump += std::fabs(static_cast<double>(script_dt) - bus_dt_was);
            bus_raw_was = script_raw_dt;
            bus_dt_was = script_dt;
            if (bus_win > 5.0) {
                log::info("PERF bus tick avg=" + std::to_string(bus_ms_sum / bus_n) + " ms max=" + std::to_string(bus_ms_max) +
                          " ms frames=" + std::to_string(bus_n) + " fps=" + std::to_string(bus_n / bus_win) +
                          " dt_jump_ms measured=" + std::to_string(1000.0 * bus_raw_jump / bus_n) +
                          " used=" + std::to_string(1000.0 * bus_dt_jump / bus_n) + " screen_hz=" + std::to_string(screen_hz));
                bus_ms_sum = bus_ms_max = bus_win = bus_raw_jump = bus_dt_jump = 0.0;
                bus_n = 0;
            }
        }
        {
            // In the bus the mouse only says where the view should go (drag right = look right, drag down = look down, in
            // the seat and outside alike, as OMSI and openOMSI); apply_bus_camera eases the view there. The camera's own
            // move is taken back: its orbit went the other way, and its zoom moved the eye out of the seat for one
            // picture on every step of the right button.
            const bool ride = bus_drive_active && omsi_bus && !camera.editor_nav;
            const float th0 = camera.theta, ph0 = camera.phi, r0 = camera.radius;
            camera.invert_zoom = panel.imgui_state().invert_zoom;
            camera.turn_button = panel.imgui_state().camera_turn;
            camera.move_keys = wasd_moves && !camera.suppress_keys;
            camera.update(window);
            if (ride) {
                bus_cam_look_dth -= camera.theta - th0;
                bus_cam_look_dph += camera.phi - ph0;
                camera.theta = th0;
                camera.phi = ph0;
                camera.radius = r0;
            }
        }
        bins_frame(glfwGetTime()); // (mod_street_bins)
        people_frame(sim_paused ? 0.f : script_dt); // (mod_people, after the bus and the traffic have moved)
        wild_frame(sim_paused ? 0.f : script_dt); // (mod_wildlife)
        clips_frame();
        // Co-op room (network, remote edits, avatars) + pedestrian mode camera (after the orbit update).
        coop_frame_tick();
        online_frame(script_dt); // (mod_online_play: the others' vehicles)
        {
            // On foot the hidden cursor is nobody's: the interface neither lights up under it nor takes its clicks.
            ImGuiIO& mio = ImGui::GetIO();
            if (coop_walk_active && !coop_walk_cursor) mio.ConfigFlags |= ImGuiConfigFlags_NoMouse;
            else mio.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
        }
        {
            // Full screen without borders: F11 (in BeamNG mode that key flies), Alt+Enter, or Vista. The window covers
            // the monitor it is mostly on and goes back to where it was.
            static bool s_key_was = false;
            const bool focused = glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0;
            const bool alt = glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS;
            const bool key = focused && ((!cfg.beamng && glfwGetKey(window, GLFW_KEY_F11) == GLFW_PRESS) ||
                                         (alt && glfwGetKey(window, GLFW_KEY_ENTER) == GLFW_PRESS));
            auto& fst = panel.imgui_state();
            static bool s_test_full = std::getenv("FEDITOR_TEST_FULLSCREEN") != nullptr; // (tests: once, when the bus drives)
            if (s_test_full && omsi_bus && omsi_bus->age > 5.f) {
                s_test_full = false;
                fst.fullscreen_request = true;
            }
            if ((key && !s_key_was) || fst.fullscreen_request) {
                fst.fullscreen_request = false;
                if (ui::display::exclusive()) ui::display::leave(window);
                else ui::monitors::set_full(window, !ui::monitors::full());
                camera.reset_mouse();
            }
            if (ui::monitors::Monitor on; ui::monitors::take_ask(on)) { // Vista > Monitores
                ui::display::leave(window);
                ui::monitors::set_full(window, true, &on);
                camera.reset_mouse();
            }
            s_key_was = key;
            ui::display::tick(window); // (Ajustes > Pantalla)
            const bool full_was = fst.fullscreen_on;
            fst.fullscreen_on = ui::monitors::full() || ui::display::exclusive();
            // Issue 15 (the view stays put after F11 on some PCs): what the first drags after it did, for the log.
            static int s_drags = 0;
            static bool s_drag_was = false;
            static float s_from[3]{};
            static std::uint64_t s_from_frame = 0;
            static double s_from_t = 0.0;
            static int s_fronts = 0; // (and where the camera is when another program comes to the front and when it goes: "the view jumps")
            static bool s_front_was = true;
            if (fst.fullscreen_on && !full_was) s_drags = 5, s_drag_was = false, s_fronts = 6, s_front_was = focused;
            if (s_fronts > 0 && focused != s_front_was) {
                s_front_was = focused;
                --s_fronts;
                char b[200];
                std::snprintf(b, sizeof(b), "FULLSCREEN focused %d: camera %.3f %.3f zoom %.2f at %.2f %.2f %.2f", focused ? 1 : 0, camera.theta, camera.phi, camera.radius, camera.target_x, camera.target_y, camera.target_z);
                log::info(b);
            }
            if (s_drags > 0) {
                const bool drag = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS || glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
                if (drag != s_drag_was) {
                    s_drag_was = drag;
                    const ImGuiWindow* const hov = ImGui::GetCurrentContext() ? ImGui::GetCurrentContext()->HoveredWindow : nullptr;
                    int ww = 0, wh = 0;
                    glfwGetWindowSize(window, &ww, &wh);
                    char b[420];
                    if (drag) {
                        s_from[0] = camera.theta, s_from[1] = camera.phi, s_from[2] = camera.radius;
                        s_from_frame = static_cast<std::uint64_t>(editor_frame_serial), s_from_t = glfwGetTime();
                        std::snprintf(b, sizeof(b), "FULLSCREEN drag begins: front %d focused %d over_ui %d held_by_ui %d capture %d hovered \"%.60s\" window %dx%d drawn %dx%d paused %d", GetForegroundWindow() == glfwGetWin32Window(window) ? 1 : 0,
                                      focused ? 1 : 0, over_ui_cam ? 1 : 0, camera.suppress_pointer ? 1 : 0, ImGui::GetIO().WantCaptureMouse ? 1 : 0, hov ? hov->Name : "", ww, wh, fbw, fbh, sim_paused ? 1 : 0);
                    } else {
                        std::snprintf(b, sizeof(b), "FULLSCREEN drag ends: turned %.3f %.3f zoom %.3f in %llu frames, %.2f s", camera.theta - s_from[0], camera.phi - s_from[1], s_from[2] > 0.f ? camera.radius / s_from[2] : 0.f,
                                      static_cast<unsigned long long>(static_cast<std::uint64_t>(editor_frame_serial) - s_from_frame), glfwGetTime() - s_from_t);
                        --s_drags;
                    }
                    log::info(b);
                }
            }
        }
        {
            // World sound listener = editor camera (OMSI space, Z up). See omsi/sound/world_sound_scene.hpp.
            float ex = 0.f, ey = 0.f, ez = 0.f;
            camera.eye_position(ex, ey, ez);
            omsi::sound::WorldSound::instance().set_listener(
                {ex, ey, ez}, {camera.target_x - ex, camera.target_y - ey, camera.target_z - ez});
            world_sound_scene.tick(edit_objects, {ex, ey, ez}, ImGui::GetIO().DeltaTime);
        }
        camera.suppress_pointer = false;
        camera.suppress_keys = false;
        if (camera.fly_speed_changed) {
            camera.fly_speed_changed = false;
            char fly_speed_buf[96];
            std::snprintf(fly_speed_buf, sizeof(fly_speed_buf),
                          "BeamNG vuelo (F11): velocidad base %.2f m/s (rueda+RMB x1.25)", camera.fly_speed);
            panel.set_status(fly_speed_buf);
        }
        if (!bus_drive_active) {
            // (also with a mouse button held, turning or flying: the map stopped coming in just then)
            if (!ui::g_speed_test.running)
                (void)maybe_stream_follow(camera.target_x, camera.target_y, camera.target_z);
        } else if (omsi_bus) {
            // driving: the map streams around the bus (the session origin never moves, so the bus
            // keeps its coordinates)
            (void)maybe_stream_follow(omsi_bus->x, omsi_bus->y, omsi_bus->z);
        }
        if (panel.current_tool() == ui::EditorTool::Tile) {
            if (!centerkachel.valid ||
                map::get_kachel_index_with_coord(cfg.global, centerkachel.gx, centerkachel.gy) < 0)
                sync_centerkachel_from_camera();
        }
        if (!bus_drive_active && !camera.fly_mode && !ui::g_speed_test.running) track_camera_after_update();
        ++editor_frame_serial;
        if (stream_cooldown_frames > 0) --stream_cooldown_frames;
        const bool rmb_cam = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        const bool mmb_cam = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
        float rmb_ex = 0.f, rmb_ey = 0.f, rmb_ez = 0.f;
        if (!camera.fly_mode && !over_ui_cam && !rmb_cam && !mmb_cam && !bus_drive_active &&
            camera.consume_ground_teleport(&rmb_ex, &rmb_ey, &rmb_ez)) {
            // BeamNG: the camera already resolved z from the surface (ground_follow) or left it on the plane;
            // the OMSI heightfield does not exist here (the shim tile is flat and hidden), so never fall back to it.
            if (cfg.beamng) {
                if (camera.ground_follow && camera.sample_ground_xy) {
                    if (const auto z = camera.sample_ground_xy(rmb_ex, rmb_ey)) {
                        camera.target_z = *z;
                        camera.ground_z = *z;
                        rmb_ez = *z;
                    }
                }
            } else if (const auto z = sample_terrain_editor_xy_opt(rmb_ex, rmb_ey)) {
                camera.target_z = *z;
                camera.ground_z = *z;
                rmb_ez = *z;
            }
            if (panel.current_tool() == ui::EditorTool::Tile) {
                const auto [wx, wy] = editor_to_world_xy(rmb_ex, rmb_ey);
                on_tile_rmb(wx, wy);
            } else {
                (void)request_tile_stream_on_rmb(rmb_ex, rmb_ey, rmb_ez);
            }
        }
        if (pending_create_tile) {
            pending_create_tile = false;
            if (!on_create_tile_here())
                log::warn("create_tile: on_create_tile_here failed");
        }
        editor_subphase_watch.emplace(main_watchdog.phase("input_edit_and_stream_schedule"));
        auto& load_gov = omsi::LoadGovernor::global();
        {
            static bool s_first_area_done = false;
            static bool s_seen_stream = false;
            static const auto s_boot = std::chrono::steady_clock::now();
            static auto s_last_input = std::chrono::steady_clock::now();
            const auto now_in = std::chrono::steady_clock::now();
            bool interacting = rmb_cam || mmb_cam || edit_mode != EditMode::None;
            if (ImGui::GetCurrentContext()) {
                const ImGuiIO& gio = ImGui::GetIO();
                interacting = interacting || gio.MouseDown[0] || gio.MouseDown[1] || gio.MouseDown[2] ||
                              gio.MouseWheel != 0.f ||
                              std::fabs(gio.MouseDelta.x) + std::fabs(gio.MouseDelta.y) > 0.5f ||
                              ImGui::IsAnyItemActive();
            }
            if (interacting) s_last_input = now_in;
            if (stream_busy()) s_seen_stream = true;
            if (!s_first_area_done && !stream_busy() &&
                (s_seen_stream || now_in - s_boot > std::chrono::seconds(8)))
                s_first_area_done = true;
            omsi::LoadGovernor::Mode gmode = omsi::LoadGovernor::Mode::Interactive;
            if (!s_first_area_done || stream_busy())
                gmode = omsi::LoadGovernor::Mode::Loading; // fill leftover frame while streaming
            else if (now_in - s_last_input > std::chrono::milliseconds(350))
                gmode = omsi::LoadGovernor::Mode::Idle;
            load_gov.begin_frame(g_editor_frame_wall_ms, gmode);
        }
        // Non-load frame cost: loading must not shrink its own budget.
        g_stream_last_render_ms = load_gov.base_ms();
        const auto load_t0 = std::chrono::steady_clock::now();
        if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: path_rails");
        // path_rails_refresh: run at max 15 Hz (every 4 frames) + budget limit
        static int s_prr_frame = 0;
        if (++s_prr_frame < 4) {
        } else {
            s_prr_frame = 0;
            if (!rmb_cam && !mmb_cam) {
                auto _watch = main_watchdog.phase("path_rails_refresh");
                auto _perf = frame_profiler.scope(MapEditorFrameProfiler::StreamApply);
                const double prr_budget = 2.0; // ms budget
                pump_path_rails_refresh();
            }
        }
        {
            auto _watch = main_watchdog.phase("save_job_pump");
            pump_save_job();
            ground_follow_pump();
            ia_tick(); // (mod_assistant_mcp; here and not with the interface: that is not drawn while minimised)
            pump_keep_edits();
            pump_recovered_ask();
        }
        {
            auto _watch = main_watchdog.phase("stream_apply");
            auto _perf = frame_profiler.scope(MapEditorFrameProfiler::StreamApply);
            pump_stream_apply();
            if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: stream_apply done");
            {
                auto _w_remesh = main_watchdog.phase("stream.async_remesh");
                // (also while driving and streaming: gated on both, the roads of a map loaded with the bus already
                //  driving never went up at all - the strips' upload is byte/ms budgeted by the LoadGovernor)
                if (!rmb_cam && !mmb_cam) pump_async_remesh();
            }
            if (panel.imgui_state().hide_onlyeditor_splines != last_hide_onlyeditor_splines) {
                auto _w_vis = main_watchdog.phase("stream.onlyeditor_spline_vis");
                last_hide_onlyeditor_splines = panel.imgui_state().hide_onlyeditor_splines;
                apply_onlyeditor_spline_visibility();
            }
            keep_onlyeditor_splines_hidden();
        }
        {
            auto _watch = main_watchdog.phase("terrain_precache");
            auto _perf = frame_profiler.scope(MapEditorFrameProfiler::TerrainPrecache);
            // [PERF] Skip terrain precache during camera orbit/pan (CAM_HITCH mitigation)
            if (!rmb_cam && !mmb_cam)
                pump_terrain_precache();
            pump_terrain_detail();
        }
        if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: terrain_precache");
        // SA after stream Finish — markers/sync must not compete with attachment GPU spawn.
        {
            auto _watch = main_watchdog.phase("spline_attachment_spawn");
            auto _perf = frame_profiler.scope(MapEditorFrameProfiler::SceneryAttachSpawn);
            double sa_ms =
                stream_busy()
                    ? (std::min)(2.0, omsi::FrameBudget::for_stream(false, g_stream_last_render_ms, 1000.0 / 30.0, 16.0)
                                     .cpu_ms_hard *
                                     0.5)
                    : (std::min)(4.0, omsi::FrameBudget::for_stream(false, g_stream_last_render_ms, 1000.0 / 60.0, 4.0)
                                     .cpu_ms_hard *
                                     0.5);
            if (bus_drive_active) sa_ms = (std::min)(sa_ms, 1.5); // (driving: a little in every picture)
            if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: sa_spawn");
            if (stream_phase != StreamPhase::Finish)
                pump_sa_spawn(sa_ms);
            else if (stream_finish_pass >= 7)
                pump_sa_spawn(sa_ms);
        }
        if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: post_sa");
        load_gov.note_load_ms(
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - load_t0).count());
        {
            static auto s_gov_log = std::chrono::steady_clock::now();
            const auto now_gov = std::chrono::steady_clock::now();
            if (stream_busy() && now_gov - s_gov_log > std::chrono::seconds(2)) {
                s_gov_log = now_gov;
                log::info("LOAD_GOV " + load_gov.summary());
            }
        }
        try {
            speed_test_frame();
        } catch (const std::exception& e) {
            log::warn(std::string("speed test: ") + e.what());
            speed_test_end("error");
        }
        // OMSI_BENCH_FLY: the camera flies a circle of 450 m round where it started (across tiles, ~30 m/s) once
        // the first load is done; FPS per 5 s window and for the whole flight to the log ("BENCHFLY ...")
        if (bench_fly_secs > 0.0) {
            static double bf_t0 = -1.0, bf_last = 0.0, bf_win_t = 0.0;
            static float bf_cx = 0.f, bf_cy = 0.f;
            static std::vector<float> bf_all, bf_win;
            static int bf_wait = 0;
            const double now_b = glfwGetTime();
            auto bf_stats = [&](std::vector<float> v, const char* tag) {
                if (v.empty()) return;
                double sum = 0.0;
                for (const float x : v) sum += x;
                std::sort(v.begin(), v.end(), std::greater<float>());
                const std::size_t n1 = (std::max)(std::size_t{1}, v.size() / 100);
                double s1 = 0.0;
                for (std::size_t i = 0; i < n1; ++i) s1 += v[i];
                char line[256];
                std::snprintf(line, sizeof(line), "BENCHFLY %s t=%.0fs frames=%zu avg_fps=%.1f low1=%.1f worst_ms=%.1f tiles=%zu", tag,
                              now_b - bf_t0, v.size(), 1000.0 * static_cast<double>(v.size()) / sum, 1000.0 / (s1 / static_cast<double>(n1)),
                              static_cast<double>(v.front()), world.tiles().size());
                log::info(line);
            };
            if (bf_t0 < 0.0) {
                if (!stream_busy() && ++bf_wait > 120) {
                    renderer.set_vsync(false);
                    bf_cx = camera.target_x;
                    bf_cy = camera.target_y;
                    bf_t0 = bf_last = bf_win_t = now_b;
                    omsi::crash_report::sample_prof_on() = true;
                    log::info("BENCHFLY start secs=" + std::to_string(static_cast<int>(bench_fly_secs)));
                }
            } else {
                const float ms = static_cast<float>((now_b - bf_last) * 1000.0);
                bf_last = now_b;
                bf_all.push_back(ms);
                bf_win.push_back(ms);
                static const double bf_speed = [] {
                    const char* e = std::getenv("OMSI_BENCH_SPEED"); // (m/s; 0 = the camera stays: the picture alone)
                    return (e && *e) ? std::atof(e) : 30.0;
                }();
                const double ang = (now_b - bf_t0) * bf_speed / 450.0;
                camera.target_x = bf_cx + 450.f * static_cast<float>(std::cos(ang)) - 450.f;
                camera.target_y = bf_cy + 450.f * static_cast<float>(std::sin(ang));
                if (const auto z = sample_terrain_editor_xy_opt(camera.target_x, camera.target_y)) {
                    camera.target_z = *z;
                    camera.ground_z = *z;
                }
                if (now_b - bf_win_t >= 5.0) {
                    bf_stats(bf_win, "win");
                    bf_win.clear();
                    bf_win_t = now_b;
                }
                if (now_b - bf_t0 >= bench_fly_secs) {
                    bf_stats(bf_all, "TOTAL");
                    glfwSetWindowShouldClose(window, GLFW_TRUE);
                }
            }
        }
        // OMSI_BENCH_TOUR=<m/s>: the camera flies over EVERY tile of the map, row by row (serpentine), with the
        // user's own settings (tile ring, radius, vsync); each slow frame is logged (SPIKE, with the tile) and, with
        // OMSI_SPIKE_PROF, the main thread's stacks of that frame are written out. OMSI_BENCH_TOUR_SECS caps it.
        {
            static const double tour_speed = [] {
                const char* e = std::getenv("OMSI_BENCH_TOUR");
                return (e && *e) ? std::atof(e) : 0.0;
            }();
            static const double spike_ms = [] {
                const char* e = std::getenv("OMSI_SPIKE_MS");
                return (e && *e) ? std::atof(e) : 25.0;
            }();
            static double tr_last = -1.0;
            static int spk_frames = 0;
            if (spike_prof && ++spk_frames == 300) spike_prof->armed = true;
            const double now_t = glfwGetTime();
            const double fr_ms = tr_last > 0.0 ? (now_t - tr_last) * 1000.0 : 0.0;
            if (spike_prof && spike_prof->armed && fr_ms > spike_ms && tr_last > 0.0) {
                spike_dump(tr_last, now_t);
                log::info("SPIKE ms=" + std::to_string(static_cast<int>(fr_ms)) + " tile=(" + std::to_string(tile_gx) +
                          "," + std::to_string(tile_gy) + ") busy=" + (stream_busy() ? "1" : "0"));
            }
            tr_last = now_t;
            {
                static double s_trim_t = 0.0;
                if (now_t - s_trim_t > 10.0) {
                    s_trim_t = now_t;
                    omsi::JobSystem::global().submit([] { omsi::big_blocks_trim(15000); }, omsi::JobSystem::Priority::Low);
                }
                // the picture goes before the loading threads and other programs (with one or two processors only at
                // the wheel: nothing else would get its turn)
                static const bool s_room = omsi::perf::usable_cpus() > 2u;
                static bool s_first = false;
                if (s_first != (s_room || bus_drive_active)) {
                    s_first = !s_first;
                    SetThreadPriority(GetCurrentThread(), s_first ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL);
                }
            }
            if (tour_speed > 0.0 && !cfg.global.tiles.empty()) {
                static std::vector<std::pair<double, double>> wps; // world xy of every tile centre
                static double tr_t0 = -1.0, tr_prev = 0.0, tr_win_t = 0.0, tr_dist = 0.0;
                static std::size_t tr_seg = 0;
                static int tr_hits[3] = {0, 0, 0};
                static int tr_wait = 0;
                static std::vector<float> tr_all, tr_win;
                // OMSI_BENCH_TOUR_PAUSE=<s>: stop on every tile centre until the stream is idle and <s> have passed
                static const double tr_pause = [] {
                    const char* e = std::getenv("OMSI_BENCH_TOUR_PAUSE");
                    return (e && *e) ? std::atof(e) : 0.0;
                }();
                static double tr_hold_t0 = -1.0;
                static std::vector<float> tr_move, tr_hold;
                static const double tr_cap = [] {
                    const char* e = std::getenv("OMSI_BENCH_TOUR_SECS");
                    return (e && *e) ? std::atof(e) : 1e9;
                }();
                auto stats = [&](std::vector<float> v, const char* tag) {
                    if (v.empty()) return;
                    double sum = 0.0;
                    int n33 = 0, n50 = 0, n100 = 0;
                    for (const float x : v) {
                        sum += x;
                        n33 += x > 33.f;
                        n50 += x > 50.f;
                        n100 += x > 100.f;
                    }
                    std::sort(v.begin(), v.end(), std::greater<float>());
                    const std::size_t n1 = (std::max)(std::size_t{1}, v.size() / 100);
                    double s1 = 0.0;
                    for (std::size_t i = 0; i < n1; ++i) s1 += v[i];
                    char line[480];
                    std::snprintf(line, sizeof(line),
                                  "BENCHTOUR %s t=%.0fs frames=%zu avg_fps=%.1f low1=%.1f worst_ms=%.1f over33=%d over50=%d "
                                  "over100=%d tile=(%d,%d) seg=%zu/%zu cam=(%.0f,%.0f) wp=(%.0f,%.0f) loaded=%zu",
                                  tag, now_t - tr_t0, v.size(), 1000.0 * static_cast<double>(v.size()) / sum,
                                  1000.0 / (s1 / static_cast<double>(n1)), static_cast<double>(v.front()), n33, n50, n100,
                                  static_cast<int>(tile_gx), static_cast<int>(tile_gy), tr_seg, wps.size(),
                                  camera.target_x, camera.target_y, tr_seg < wps.size() ? wps[tr_seg].first : 0.0,
                                  tr_seg < wps.size() ? wps[tr_seg].second : 0.0, world.tiles().size());
                    log::info(line);
                    const auto ft = world::find_existing_tile_at_world(cfg.global, camera.target_x + tile_ox, camera.target_y + tile_oy);
                    log::info(std::string("BENCHTOUR dbg find=") + (ft ? std::to_string(ft->grid_x) + "," + std::to_string(ft->grid_y) : "none") +
                              " busy=" + (stream_busy() ? "1" : "0"));
                };
                if (tr_t0 < 0.0) {
                    if (!stream_busy() && ++tr_wait > 120) {
                        std::vector<std::pair<int, int>> g;
                        for (const auto& t : cfg.global.tiles) g.emplace_back(t.grid_y, t.grid_x);
                        std::sort(g.begin(), g.end());
                        g.erase(std::unique(g.begin(), g.end()), g.end());
                        // serpentine: even rows left to right, odd rows back
                        std::vector<std::pair<int, int>> order;
                        for (std::size_t i = 0; i < g.size();) {
                            std::size_t j = i;
                            while (j < g.size() && g[j].first == g[i].first) ++j;
                            if (((g[i].first % 2) + 2) % 2) std::reverse(g.begin() + static_cast<std::ptrdiff_t>(i),
                                                                         g.begin() + static_cast<std::ptrdiff_t>(j));
                            order.insert(order.end(), g.begin() + static_cast<std::ptrdiff_t>(i),
                                         g.begin() + static_cast<std::ptrdiff_t>(j));
                            i = j;
                        }
                        // (the whole map's layout, as the streaming finds tiles by: the loaded one knows only the 9x9 and
                        //  put the rest ~16 km off, where nothing ever streamed in)
                        const auto layout = map::build_map_tile_layout(cfg.global);
                        {
                            const auto a = map::tile_origin_xy(layout, tile_gx, tile_gy);
                            const auto b = map::tile_origin_xy(world.tile_layout(), tile_gx, tile_gy);
                            log::info("BENCHTOUR frame full=(" + std::to_string(a.first) + "," + std::to_string(a.second) +
                                      ") loaded=(" + std::to_string(b.first) + "," + std::to_string(b.second) + ")");
                        }
                        for (const auto& [gy, gx] : order) {
                            const auto o = map::tile_origin_xy(layout, gx, gy);
                            const float s = map::tile_size_meters_at_grid(cfg.global, layout, gx, gy);
                            // the streaming's own lookup decides: the first guess it maps back to this very tile
                            const double cand[3][2] = {{o.first + s * 0.5 - tile_ox, o.second + s * 0.5 - tile_oy},
                                                       {(gx - tile_gx + 0.5) * s, (gy - tile_gy + 0.5) * s},
                                                       {(gx - tile_gx + 0.5) * s, (tile_gy - gy + 0.5) * s}};
                            for (int k = 0; k < 3; ++k) {
                                const auto ft = world::find_existing_tile_at_world(
                                    cfg.global, static_cast<float>(cand[k][0]) + tile_ox, static_cast<float>(cand[k][1]) + tile_oy);
                                if (ft && ft->grid_x == gx && ft->grid_y == gy) {
                                    wps.emplace_back(cand[k][0], cand[k][1]);
                                    ++tr_hits[k];
                                    break;
                                }
                            }
                        }
                        log::info("BENCHTOUR wp_found full=" + std::to_string(tr_hits[0]) + " rel=" + std::to_string(tr_hits[1]) +
                                  " rel_flip=" + std::to_string(tr_hits[2]) + " of " + std::to_string(order.size()));
                        tr_t0 = tr_prev = tr_win_t = now_t;
                        log::info("BENCHTOUR start tiles=" + std::to_string(wps.size()) + " speed=" +
                                  std::to_string(static_cast<int>(tour_speed)));
                    }
                } else {
                    const float ms = static_cast<float>((now_t - tr_prev) * 1000.0);
                    tr_prev = now_t;
                    tr_all.push_back(ms);
                    tr_win.push_back(ms);
                    if (tr_hold_t0 >= 0.0) {
                        tr_hold.push_back(ms);
                        const bool idle = !stream_busy();
                        if ((idle && now_t - tr_hold_t0 >= tr_pause) || now_t - tr_hold_t0 > 20.0) {
                            stats(tr_move, "move");
                            stats(tr_hold, idle ? "hold" : "hold_timeout");
                            tr_move.clear();
                            tr_hold.clear();
                            tr_hold_t0 = -1.0;
                        }
                    } else {
                        tr_move.push_back(ms);
                    }
                    if (tr_hold_t0 < 0.0)
                    tr_dist += tour_speed * (std::min)(0.1, static_cast<double>(ms) / 1000.0);
                    // walk the polyline by distance
                    double wx = wps.front().first, wy = wps.front().second;
                    while (tr_seg + 1 < wps.size()) {
                        const double ax = wps[tr_seg].first, ay = wps[tr_seg].second;
                        const double bx = wps[tr_seg + 1].first, by = wps[tr_seg + 1].second;
                        const double len = std::hypot(bx - ax, by - ay);
                        if (tr_dist <= len) {
                            const double u = len > 0.0 ? tr_dist / len : 1.0;
                            wx = ax + (bx - ax) * u;
                            wy = ay + (by - ay) * u;
                            break;
                        }
                        tr_dist -= len;
                        ++tr_seg;
                        wx = bx;
                        wy = by;
                        if (tr_pause > 0.0) { // (arrived at this tile centre: hold here)
                            tr_dist = 0.0;
                            tr_hold_t0 = now_t;
                            break;
                        }
                    }
                    camera.target_x = static_cast<float>(wx - tile_ox);
                    camera.target_y = static_cast<float>(wy - tile_oy);
                    if (const auto z = sample_terrain_editor_xy_opt(camera.target_x, camera.target_y)) {
                        camera.target_z = *z;
                        camera.ground_z = *z;
                    }
                    if (now_t - tr_win_t >= 5.0) {
                        stats(tr_win, "win");
                        tr_win.clear();
                        tr_win_t = now_t;
                    }
                    if (tr_seg + 1 >= wps.size() || now_t - tr_t0 >= tr_cap) {
                        stats(tr_all, "TOTAL");
                        glfwSetWindowShouldClose(window, GLFW_TRUE);
                    }
                }
            }
        }
        if ((panel.random_tile_stress_enabled() || stream_stress_left > 0) && !stream_busy() &&
            edit_mode == EditMode::None && !cfg.global.tiles.empty()) {
            if (--random_hop_cd <= 0) {
                random_hop_cd = panel.random_tile_stress_enabled() ? 120 : 60;
                const auto& ref =
                    cfg.global.tiles[static_cast<std::size_t>(std::rand()) % cfg.global.tiles.size()];
                const auto layout = world.tile_layout();
                const auto origin = map::tile_origin_xy(layout, ref.grid_x, ref.grid_y);
                const float size_m =
                    map::tile_size_meters_at_grid(cfg.global, layout, ref.grid_x, ref.grid_y);
                const float wx = origin.first + size_m * 0.5f;
                const float wy = origin.second + size_m * 0.5f;
                camera.target_x = wx - tile_ox;
                camera.target_y = wy - tile_oy;
                if (const auto z = sample_terrain_editor_xy_opt(camera.target_x, camera.target_y)) {
                    camera.target_z = *z;
                    camera.ground_z = *z;
                }
                log_watch_scos("streamStressHop");
                log::info("streamStress hop tile=(" + std::to_string(ref.grid_x) + "," +
                          std::to_string(ref.grid_y) + ") center=(" + std::to_string(tile_gx) + "," +
                          std::to_string(tile_gy) + ") camEditor=(" + std::to_string(camera.target_x) + "," +
                          std::to_string(camera.target_y) + ") tile_ox=" + std::to_string(tile_ox));
                for (const auto& o : edit_objects) {
                    if (o.id != 90 && o.id != 91 && o.id != 92) continue;
                    const float wx = o.position.x + tile_ox;
                    const float wy = o.position.y + tile_oy;
                    std::int32_t tgx = ref.grid_x, tgy = ref.grid_y;
                    for (const auto& sp : scene_places)
                        if (sp.alive && sp.object_id == o.id) {
                            tgx = sp.tile_gx;
                            tgy = sp.tile_gy;
                            break;
                        }
                    const auto tile_o = map::tile_origin_xy(world.tile_layout(), tgx, tgy);
                    log::info("streamStress obj=" + std::to_string(o.id) + " editor=(" +
                              std::to_string(o.position.x) + "," + std::to_string(o.position.y) + ")" +
                              " world=(" + std::to_string(wx) + "," + std::to_string(wy) + ")" +
                              " local@(" + std::to_string(tgx) + "," + std::to_string(tgy) + ")=(" +
                              std::to_string(wx - tile_o.first) + "," + std::to_string(wy - tile_o.second) +
                              ")");
                }
                if (stream_stress_left > 0) --stream_stress_left;
            }
        }
        pump_group_settle();
        if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: post_group_settle");

        if (marquee.phase != MarqueePhase::None && !over_ui) {
            float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            const float aspect = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
            float wvp_m[16]{};
            camera.build_world_view_proj(aspect, wvp_m);
            if (marquee.phase == MarqueePhase::Select && marquee.dragging) {
                marquee.sx1 = mx;
                marquee.sy1 = my;
                // Circle: paint frame-a-frame (add/remove) without leaving the mode.
                // Lasso: accumulate polyline; select on release. Recuadro: grow box, select on release.
                if (sel_shape == SelShapeMode::Lasso || sel_shape == SelShapeMode::Circle) {
                    if (sel_lasso_pts.empty() ||
                        (mx - sel_lasso_pts.back().x) * (mx - sel_lasso_pts.back().x) +
                                (my - sel_lasso_pts.back().y) * (my - sel_lasso_pts.back().y) >
                            9.f)
                        sel_lasso_pts.push_back({mx, my});
                }
                if (sel_shape == SelShapeMode::Circle) {
                    const bool remove = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0 ||
                                        (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                    // Cap work per frame so huge scenes don't stall the main thread.
                    std::size_t budget = 8;
                    while (sel_circle_brush_upto < sel_lasso_pts.size() && budget > 0) {
                        const auto& p = sel_lasso_pts[sel_circle_brush_upto++];
                        apply_circle_brush_at(p.x, p.y, fw, fh, wvp_m, remove);
                        --budget;
                    }
                    // Always paint under the live cursor this frame.
                    apply_circle_brush_at(mx, my, fw, fh, wvp_m, remove);
                }
                update_marquee_box(fw, fh, wvp_m);
            } else if (marquee.phase == MarqueePhase::Placing) {
                // follows the mouse also while tiles stream in (it used to freeze until streaming ended)
                camera.ground_z = camera.target_z;
                if (const auto hit = camera.hit_ground_xy(mx, my, fw, fh)) update_marquee_placing(hit->x, hit->y);
            }
        }

        // Grab: XY only (keep Z offset + rotation). Rotate: yaw from mouse around object.
        if (edit_mode != EditMode::Grab) node_hkeep_valid = false; // (a new node G captures the heights again)
        if (edit_mode != EditMode::None && (!over_ui || node_gz_drive.active)) {
            float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            camera.ground_z = camera.target_z;
            if (edit_mode == EditMode::GrabHeight) {
                const float my_v = (coop_walk_active && coop_walk_edit) ? -walk.pitch * 400.f : my;
                float dz = (grab_height_my0 - my_v) * 0.025f;
                // Snap (Ctrl+Alt) in G+Z too: the height of the vertex / edge / face under the mouse (G+Z ignored it)
                if (panel.imgui_state().grab_snap && (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                    (GetAsyncKeyState(VK_MENU) & 0x8000) && !shift_s_move.active) {
                    const bool node_h = node_height_mode && grab_spline_id != 0;
                    const std::int32_t h_oid =
                        (!node_h && selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size())
                            ? edit_objects[static_cast<std::size_t>(selected_object)].id
                            : 0;
                    const std::int32_t h_sid =
                        node_h ? grab_spline_id
                               : ((selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
                                      ? edit_splines[static_cast<std::size_t>(selected_spline)].id
                                      : 0);
                    if ((h_oid != 0 || h_sid != 0) && grab_snap_update(mx, my, fw, fh, h_oid, h_sid)) {
                        if (!node_h) {
                            dz = grab_snap.tz - grab_start_z;
                        } else if (spline_grab_target == 4) { // (the node's height before this drag)
                            dz = grab_snap.tz - node_grab_snap_primary.position.z;
                        } else if (spline_grab_target == 3) {
                            dz = grab_snap.tz - spline::evaluate_spline(node_grab_snap_primary, node_grab_snap_primary.length).z;
                        }
                    }
                } else {
                    grab_snap.hit = false;
                }
                if (node_height_mode && grab_spline_id != 0) {
                    auto* sp = find_spline_by_id(grab_spline_id);
                    if (sp) {
                        // Absolute from snapshot (restore then apply) so the drag is not cumulative.
                        *sp = node_grab_snap_primary;
                        if (node_grab_snap_has_prev)
                            if (auto* p = find_spline_by_id(node_grab_snap_prev.id)) *p = node_grab_snap_prev;
                        if (node_grab_snap_has_next)
                            if (auto* n = find_spline_by_id(node_grab_snap_next.id)) *n = node_grab_snap_next;
                        int kind = 0;
                        if (spline_grab_target == 4) kind = 1;      // start (no prev)
                        else if (spline_grab_target == 1) kind = 3; // middle -> grads
                        else if (spline_grab_target == 3) kind = sp->next_id ? 0 : 2;
                        apply_node_delta_h(*sp, kind, dz);
                        remesh_spline(*sp, true);
                        if (node_grab_snap_has_prev)
                            if (auto* p = find_spline_by_id(node_grab_snap_prev.id)) remesh_spline(*p, true);
                        if (node_grab_snap_has_next)
                            if (auto* n = find_spline_by_id(node_grab_snap_next.id)) remesh_spline(*n, true);
                    }
                } else if (shift_s_move.active) {
                    static double last_ss_h = 0.0;
                    const double now_h = glfwGetTime();
                    const bool big = shift_s_move.items.size() > 64;
                    if (!(big && (now_h - last_ss_h) < 0.033)) {
                        last_ss_h = now_h;
                        shift_s_move_apply(shift_s_move.cur_dx, shift_s_move.cur_dy, dz, true, true);
                    }
                } else if (group_grab_active) {
                    for (std::size_t i = 0; i < group_grab_index.size(); ++i) {
                        if (group_grab_kind[i] == 0) {
                            auto& o = edit_objects[static_cast<std::size_t>(group_grab_index[i])];
                            o.position.x = grab_start_x + group_off_x[i];
                            o.position.y = grab_start_y + group_off_y[i];
                            o.position.z = group_grab_start_z[i] + dz;
                            sync_object_gpu(o);
                        } else {
                            auto& s = edit_splines[static_cast<std::size_t>(group_grab_index[i])];
                            s.position.x = grab_start_x + group_off_x[i];
                            s.position.y = grab_start_y + group_off_y[i];
                            s.position.z = group_grab_start_z[i] + dz;
                            remesh_spline(s, true);
                        }
                    }
                } else if (group_rotate_active) {
                    for (std::size_t i = 0; i < group_grab_index.size(); ++i) {
                        if (group_grab_kind[i] == 0) {
                            auto& o = edit_objects[static_cast<std::size_t>(group_grab_index[i])];
                            o.position.z = group_grab_start_z[i] + dz;
                            sync_object_gpu(o);
                        } else {
                            auto& s = edit_splines[static_cast<std::size_t>(group_grab_index[i])];
                            s.position.z = group_grab_start_z[i] + dz;
                            remesh_spline(s, true);
                        }
                    }
                } else if (selected_object >= 0 &&
                    static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                    auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                    if (spline_attach_spawn_ids.count(o.id)) {
                        if (const auto sa_it = spline_attach_obj_to_entry.find(o.id);
                            sa_it != spline_attach_obj_to_entry.end()) {
                            auto& entry = edit_spline_attachments[sa_it->second];
                            entry.att.offset_y = grab_start_sa_offset_y + dz;
                            update_spline_attachment_entry_poses(sa_it->second);
                        }
                    } else {
                        o.position.x = grab_start_x;
                        o.position.y = grab_start_y;
                        o.position.z = grab_start_z + dz;
                        sync_object_gpu(o);
                        show_object_at(static_cast<std::size_t>(selected_object));
                    }
                } else if (selected_spline >= 0 &&
                           static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                    auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                    s.position.x = grab_start_x;
                    s.position.y = grab_start_y;
                    s.position.z = grab_start_z + dz;
                    remesh_spline(s, true);
                    update_spline_panel_live(static_cast<std::size_t>(selected_spline));
                }
                adjust_hud.set_current(current_ref_z());
                if (panel.imgui_primary() && adjust_hud_imgui.active && !adjust_hud_imgui.user_editing)
                    adjust_hud_imgui.current = current_ref_z();
                } else if (edit_mode == EditMode::EditSplineGrad && selected_spline >= 0 &&
                           static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                    auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                    const float new_g =
                        (std::clamp)(grad_edit_base + (grab_height_my0 - my) * 0.04f, -100.f, 100.f);
                    if (grad_edit_is_start) s.start_grad = new_g;
                    else s.end_grad = new_g;
                    remesh_spline(s, true);
                    update_spline_panel_live(static_cast<std::size_t>(selected_spline));
                } else if (auto hit = [&]() {
                               // walk-edit: the first-person camera's ground plane is at eye height; the
                               // crosshair's aim point (walk tick) is where the object goes
                               auto h = camera.hit_ground_xy(mx, my, fw, fh);
                               if (node_gz_drive.active && edit_mode == EditMode::Grab) {
                                   // a node's X / Y arrow drives the G move: the point on the axis, not the mouse
                                   if (!h) h.emplace();
                                   h->x = node_gz_drive.x;
                                   h->y = node_gz_drive.y;
                                   h->z = node_gz_drive.z;
                               }
                               if (coop_walk_active && coop_walk_edit) {
                                   if (!h) h.emplace();
                                   h->x = walk_aim[0];
                                   h->y = walk_aim[1];
                                   h->z = walk_aim[2];
                               }
                               // Inspector "Snap con Ctrl+Alt": the vertex / edge / face under the mouse
                               if (edit_mode == EditMode::Grab && panel.imgui_state().grab_snap &&
                                   (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_MENU) & 0x8000) &&
                                   (selected_object >= 0 || selected_spline >= 0) && !group_grab_active &&
                                   !shift_s_move.active) {
                                   const std::int32_t s_oid =
                                       (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size())
                                           ? edit_objects[static_cast<std::size_t>(selected_object)].id
                                           : 0;
                                   const std::int32_t s_sid =
                                       (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
                                           ? edit_splines[static_cast<std::size_t>(selected_spline)].id
                                           : 0;
                                   if (grab_snap_update(mx, my, fw, fh, s_oid, s_sid)) {
                                       if (!h) h.emplace();
                                       h->x = grab_snap.tx;
                                       h->y = grab_snap.ty;
                                       h->z = grab_snap.tz;
                                   }
                               } else {
                                   grab_snap.hit = false;
                               }
                               return h;
                           }()) {
                if ((sco_path_edit.moving || sco_path_edit.following || sco_path_edit.placing) &&
                    (edit_mode == EditMode::Grab || edit_mode == EditMode::SplineFollow) &&
                    sco_path_edit.sel >= 0) {
                    apply_sco_path_hit(hit->x, hit->y, hit->z);
                } else if (edit_mode == EditMode::Grab) {
                    const bool ctrl_grab = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0 && !group_grab_active && !shift_s_move.active &&
                                           selected_entrypoint < 0 &&
                                           !((GetAsyncKeyState(VK_MENU) & 0x8000) && panel.imgui_state().grab_snap);
                    static bool path_align_undo_armed = false;
                    bool path_align_this_frame = false;
                    map::SplineInst* sn_s = nullptr;
                    map::MapObjectInst* sn_o = nullptr;
                    if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                        sn_o = &edit_objects[static_cast<std::size_t>(selected_object)];
                        if (spline_attach_spawn_ids.count(sn_o->id)) sn_o = nullptr; // (it follows its street)
                    } else if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                        sn_s = &edit_splines[static_cast<std::size_t>(selected_spline)];
                    }
                    if (ctrl_grab && (sn_s || sn_o)) {
                        const float aspect = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                        float wvp_align[16]{};
                        camera.build_world_view_proj(aspect, wvp_align);
                        // [PERF] the scan over every path end of the scene: again only when the mouse moved
                        // or the camera did, at most every 60 ms (it ran every frame while Ctrl was held)
                        static PathEndpointPick s_pp_cache{};
                        static float s_pp_mx = -1.e9f, s_pp_my = -1.e9f, s_pp_cam = 0.f;
                        static double s_pp_t = 0.0;
                        static std::int32_t s_pp_for = 0;
                        const double pp_now = glfwGetTime();
                        const float cam_sig = camera.target_x * 0.37f + camera.target_y * 0.61f + camera.radius +
                                              camera.theta * 13.f + camera.phi * 7.f;
                        const std::int32_t me = sn_s ? sn_s->id : sn_o->id;
                        if (me != s_pp_for ||
                            ((std::fabs(mx - s_pp_mx) + std::fabs(my - s_pp_my) > 1.5f || cam_sig != s_pp_cam || pp_now - s_pp_t > 0.25) &&
                             pp_now - s_pp_t >= 0.06)) {
                            pick_skip_id = me;
                            pick_skip_object = sn_o != nullptr;
                            s_pp_cache = pick_path_endpoint_near_mouse(mx, my, fw, fh, wvp_align);
                            pick_skip_id = 0;
                            s_pp_for = me;
                            s_pp_mx = mx;
                            s_pp_my = my;
                            s_pp_cam = cam_sig;
                            s_pp_t = pp_now;
                        }
                        if (sn_s && spline_grab_target != 0) {
                            // one of its nodes: that one goes to the end under the mouse, the street does not turn
                            if (s_pp_cache.valid && s_pp_cache.owner_id != sn_s->prev_id && s_pp_cache.owner_id != sn_s->next_id) {
                                float cx = 0.f, cy = 0.f, cz = 0.f, ch = 0.f;
                                if (centerline_at_path_pick(s_pp_cache, cx, cy, cz, ch)) hit->x = cx, hit->y = cy;
                            }
                        } else {
                            if (s_pp_cache.valid && !path_align_undo_armed) {
                                push_undo("path_align_grab");
                                path_align_undo_armed = true;
                            }
                            const int was = snap_hold.done_turn;
                            path_align_this_frame = snap_piece(sn_s, sn_o, s_pp_cache);
                            if (path_align_this_frame && was != snap_hold.done_turn) sync_all_end_markers();
                        }
                    } else {
                        path_align_undo_armed = false;
                        snap_let_go(sn_s, sn_o);
                    }
                    if (!path_align_this_frame) {
                    if (shift_s_move.active) {
                        static double last_ss_xy = 0.0;
                        const double now_g = glfwGetTime();
                        const bool big = shift_s_move.items.size() > 64;
                        if (!shift_s_move.have_ref) {
                            shift_s_move.ref_mx = hit->x;
                            shift_s_move.ref_my = hit->y;
                            shift_s_move.have_ref = true;
                        }
                        if (!(big && (now_g - last_ss_xy) < 0.033)) {
                            last_ss_xy = now_g;
                            const float dx = hit->x - shift_s_move.ref_mx;
                            const float dy = hit->y - shift_s_move.ref_my;
                            // One shared delta for every id → distances preserved exactly.
                            shift_s_move_apply(dx, dy, 0.f, true, false);
                        }
                    } else if (group_grab_active) {
                        static double last_group_grab_upd = 0.0;
                        const double now_g = glfwGetTime();
                        const bool big = group_grab_index.size() > 64;
                        if (!group_grab_have_mouse_ref) {
                            group_grab_ref_mx = hit->x;
                            group_grab_ref_my = hit->y;
                            group_grab_have_mouse_ref = true;
                            xform_soa_grab_last_dx = 0.f;
                            xform_soa_grab_last_dy = 0.f;
                            xform_soa.rebuild_from(edit_objects);
                        }
                        if (!(big && (now_g - last_group_grab_upd) < 0.033)) {
                        last_group_grab_upd = now_g;
                        const float dx = hit->x - group_grab_ref_mx;
                        const float dy = hit->y - group_grab_ref_my;
                        static std::vector<std::int32_t> soa_ids;
                        soa_ids.clear();
                        if (soa_ids.capacity() < group_grab_ids.size()) soa_ids.reserve(group_grab_ids.size());
                        for (std::size_t i = 0; i < group_grab_index.size(); ++i) {
                            if (group_grab_kind[i] == 0 && i < group_grab_ids.size())
                                soa_ids.push_back(group_grab_ids[i]);
                        }
                        xform_soa.apply_delta(soa_ids, dx - xform_soa_grab_last_dx, dy - xform_soa_grab_last_dy);
                        xform_soa_grab_last_dx = dx;
                        xform_soa_grab_last_dy = dy;
                        for (std::size_t i = 0; i < group_grab_index.size(); ++i) {
                            const float nx = group_grab_mesh_ox[i] + dx;
                            const float ny = group_grab_mesh_oy[i] + dy;
                            if (group_grab_kind[i] == 0) {
                                auto& o = edit_objects[static_cast<std::size_t>(group_grab_index[i])];
                                if (const auto it = xform_soa.id_to_i.find(o.id); it != xform_soa.id_to_i.end()) {
                                    o.position.x = xform_soa.x[it->second];
                                    o.position.y = xform_soa.y[it->second];
                                } else {
                                    o.position.x = nx;
                                    o.position.y = ny;
                                }
                                for (auto& sp : scene_places) {
                                    if (sp.object_id == o.id && sp.alive) {
                                        const float tdx2 = o.position.x - sp.tx;
                                        const float tdy2 = o.position.y - sp.ty;
                                        sp.tx = o.position.x;
                                        sp.ty = o.position.y;
                                        renderer.translate_chunk(sp.chunk, tdx2, tdy2, 0.f);
                                    }
                                }
                            } else {
                                auto& s = edit_splines[static_cast<std::size_t>(group_grab_index[i])];
                                s.position.x = nx;
                                s.position.y = ny;
                                // Mesh baked at start; one shared world translation (dx,dy).
                                set_spline_chunk_offset(s.id, dx, dy, 0.f);
                                set_path_rails_offset(s.id, false, dx, dy, 0.f);
                            }
                        }
                        } // group grab throttle
                    } else if (selected_entrypoint >= 0 &&
                               static_cast<std::size_t>(selected_entrypoint) < entry_chunks.size()) {
                        auto& ec = entry_chunks[static_cast<std::size_t>(selected_entrypoint)];
                        if (ec.ep_index >= 0 &&
                            static_cast<std::size_t>(ec.ep_index) < cfg.global.entrypoints.size()) {
                            auto& ep = cfg.global.entrypoints[static_cast<std::size_t>(ec.ep_index)];
                            ep.position.x = hit->x + tile_ox;
                            ep.position.y = hit->y + tile_oy;
                            // Keep local pose coherent (worldcoords maps use local + category).
                            const auto [ep_gx, ep_gy] = tile_at_world_xy(ep.position.x, ep.position.y);
                            const auto [ep_lx, ep_ly] = tile_local_from_world(ep.position.x, ep.position.y, ep_gx, ep_gy);
                            ep.category = map::entrypoint_category_for_tile(cfg.global, ep_gx, ep_gy);
                            ep.position_local.x = ep_lx;
                            ep.position_local.y = ep_ly;
                            refresh_entry_matrix(ec);
                        }
                    } else if (selected_object >= 0 &&
                        static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                        auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                        float gx = hit->x, gy = hit->y;
                        if (obj_grab_axis == 0 || obj_grab_axis == 1) {
                            // X / Y lock: the point on the axis line through the G start nearest the cursor
                            float ax = obj_grab_axis == 0 ? 1.f : 0.f, ay = obj_grab_axis == 1 ? 1.f : 0.f;
                            if (obj_grab_axis_local) {
                                // object axes in world (omsi_object_rotation_matrix: RotationZ(-heading))
                                const float a = grab_start_yaw * (3.14159265f / 180.f);
                                if (obj_grab_axis == 0) ax = std::cos(a), ay = -std::sin(a);
                                else ax = std::sin(a), ay = std::cos(a);
                            }
                            const float t = (gx - grab_start_x) * ax + (gy - grab_start_y) * ay;
                            gx = grab_start_x + ax * t;
                            gy = grab_start_y + ay * t;
                        }
                        if (spline_attach_spawn_ids.count(o.id))
                            apply_spline_attach_follow_xy(o, gx, gy);
                        else
                            apply_sco_follow_xy(o, gx, gy);
                    } else if (selected_spline >= 0 &&
                               static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                        // CRÍTICO: no mantener referencia viva a edit_splines — fill_to_fixed_end /
                        // ensure_temp hacen push_back y invalidan `s` → AV 0xC0000005 en
                        // set_spline_chunk_offset(s.id, ...) al final de este bloque.
                        const std::int32_t grab_sid = edit_splines[static_cast<std::size_t>(selected_spline)].id;
                        auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                        const float max_r = panel.spline_max_radius();
                        const bool stick = panel.imgui_state().spline_stick_chain;
                        // node moves: the heights as they were when the G began (put back after each refit)
                        if ((spline_grab_target >= 2 || (spline_grab_target == 1 && edit_mode != EditMode::GrabHeight)) &&
                            (!node_hkeep_valid || node_hkeep_sid != grab_sid))
                            node_hkeep_capture(grab_sid);

                        if (spline_grab_target == 1) {
                            // Centro: cadena → solo gradientes; aislada → rot/L/R extremos fijos.
                            const bool chained = (s.prev_id != 0 && s.next_id != 0);
                            if (chained || edit_mode == EditMode::GrabHeight)
                                fit_isolated_center_drag(s, hit->x, hit->y, hit->z, 3, max_r);
                            else {
                                fit_isolated_center_drag(s, hit->x, hit->y, hit->z, 0, max_r);
                                // the new length moved the end height through the gradients: put back the start
                                // and end heights it had when the G began (a last spline with prev and no next)
                                node_hkeep_apply(grab_sid);
                            }
                            remesh_spline_one(s, true, false);
                        } else if (spline_grab_target == 3) {
                            // Ejemplo B: nodo final libre — RR (start fijo, fin → mouse)
                            float L = 0.f, R = 0.f;
                            spline::fit_spline_to_xy(s.position.x, s.position.y, s.heading_deg,
                                                     hit->x, hit->y, L, R);
                            if (L < 0.25f) L = 0.25f;
                            if (max_r > 0.f && std::fabs(R) > max_r) {
                                const float sign = (R >= 0.f) ? 1.f : -1.f;
                                R = sign * max_r;
                                spline::fit_spline_to_xy(s.position.x, s.position.y, s.heading_deg,
                                                         hit->x, hit->y, L, R);
                                if (L < 0.25f) L = 0.25f;
                            }
                            s.length = L;
                            s.radius = R;
                            node_hkeep_apply(grab_sid); // (its end height stays as it was)
                            remesh_spline_one(s, true, false);
                        } else if (spline_grab_target == 4) {
                            // Start libre → mouse; fin fijo (XYZ + heading) vía biarc.
                            // SOLO por grab_sid: fill_to_fixed_end puede push_back y matar `s`.
                            const float fex = chain_fix_next_ex;
                            const float fey = chain_fix_next_ey;
                            const float feh = chain_fix_next_eh;
                            std::filesystem::path keep_sli;
                            if (auto* sp0 = find_spline_by_id(grab_sid))
                                keep_sli = sp0->sli_path;
                            float best_h0 = grab_start_yaw;
                            float best_score = 1.e30f;
                            for (int k = 0; k < 36; ++k) {
                                const float h0 = grab_start_yaw + static_cast<float>(k - 18) * 10.f;
                                float L = 0.f, R = 0.f;
                                if (!spline::fit_spline_to_end_heading(hit->x, hit->y, h0, fex, fey, feh, L,
                                                                        R) ||
                                    L < 0.25f)
                                    continue;
                                map::SplineInst tmp{};
                                tmp.position.x = hit->x;
                                tmp.position.y = hit->y;
                                tmp.position.z = grab_start_z;
                                tmp.heading_deg = h0;
                                tmp.length = L;
                                tmp.radius = R;
                                const auto e = spline::evaluate_spline(tmp, tmp.length);
                                const float gap = std::hypot(e.x - fex, e.y - fey);
                                float eh = e.heading_rad * (180.f / 3.14159265f) - feh;
                                while (eh > 180.f) eh -= 360.f;
                                while (eh < -180.f) eh += 360.f;
                                const float score = gap * 25.f + std::fabs(eh);
                                if (score < best_score) {
                                    best_score = score;
                                    best_h0 = h0;
                                    if (score < 0.5f) break;
                                }
                            }
                            park_fill_temps();
                            if (auto* sp = find_spline_by_id(grab_sid)) {
                                sp->position.x = hit->x;
                                sp->position.y = hit->y;
                                sp->position.z = grab_start_z;
                                sp->heading_deg = best_h0;
                                sp->sli_path = keep_sli;
                            }
                            // head=0 → reshape grab_sid desde mouse hasta fin fijo
                            fill_to_fixed_end(0, grab_sid, fex, fey, feh, max_r, 2);
                            // Tras fill: NUNCA tocar `s` (puede estar invalidado)
                            if (fill_temp_ids.empty()) node_hkeep_apply(grab_sid); // (start and end heights kept)
                            if (auto* sp = find_spline_by_id(grab_sid)) {
                                sp->sli_path = keep_sli;
                                remesh_spline_one(*sp, true, false);
                            } else {
                                log::warn("[nodo] target4: grab_sid=" + std::to_string(grab_sid) +
                                          " missing after fill");
                            }
                            for (std::int32_t tid : fill_temp_ids) {
                                if (auto* ts = find_spline_by_id(tid)) {
                                    if (ts->sli_path.empty()) ts->sli_path = keep_sli;
                                    remesh_spline_one(*ts, true, false);
                                }
                            }
                            log::info("[nodo] target4 done sid=" + std::to_string(grab_sid) +
                                      " temps=" + std::to_string(fill_temp_ids.size()) +
                                      " edit_n=" + std::to_string(edit_splines.size()));
                        } else if (spline_grab_target == 2) {
                            // Joint libre en mouse.
                            // - 1 ender (A): RR de A + biarc de cada starter B (fin fijo).
                            // - N enders (A1..An): biarc de TODAS las A (start fijo → joint)
                            //   + biarc de cada B (joint → fin fijo).
                            try {
                            for (std::size_t li = 0; li < node_sli_lock_ids.size(); ++li) {
                                if (auto* p = find_spline_by_id(node_sli_lock_ids[li])) {
                                    if (p->sli_path != node_sli_lock_paths[li]) {
                                        log::warn("[nodo] sli override blocked id=" +
                                                  std::to_string(p->id) + " kept=" +
                                                  omsi::path_utf8(node_sli_lock_paths[li].filename()));
                                        p->sli_path = node_sli_lock_paths[li];
                                    }
                                }
                            }
                            // NUNCA guardar puntero a edit_splines: ensure_temp hace push_back
                            // y invalida referencias → AV 0xC0000005.
                            const std::int32_t primary_id = grab_sid; // no usar s.id tras posible realloc
                            log::info("[nodo] G target2 begin primary=" + std::to_string(primary_id) +
                                      " multi_end_cand=" + std::to_string(node_ender_ids.size()) +
                                      " starters=" + std::to_string(node_starter_ids.size()) +
                                      " edit_n=" + std::to_string(edit_splines.size()) +
                                      " temps=" + std::to_string(fill_temp_ids.size()) +
                                      " pool=" + std::to_string(fill_temp_pool.size()));
                            for (std::size_t si = 0; si < node_starter_ids.size();) {
                                bool is_en = false;
                                for (std::int32_t eid : node_ender_ids)
                                    if (eid == node_starter_ids[si]) {
                                        is_en = true;
                                        break;
                                    }
                                if (is_en) {
                                    node_starter_ids.erase(node_starter_ids.begin() +
                                                           static_cast<std::ptrdiff_t>(si));
                                    if (si < node_starter_fex.size())
                                        node_starter_fex.erase(node_starter_fex.begin() +
                                                               static_cast<std::ptrdiff_t>(si));
                                    if (si < node_starter_fey.size())
                                        node_starter_fey.erase(node_starter_fey.begin() +
                                                               static_cast<std::ptrdiff_t>(si));
                                    if (si < node_starter_feh.size())
                                        node_starter_feh.erase(node_starter_feh.begin() +
                                                               static_cast<std::ptrdiff_t>(si));
                                } else
                                    ++si;
                            }
                            const bool multi_end = node_ender_ids.size() > 1;
                            float jx = hit->x, jy = hit->y, jz = hit->z;
                            float jh = node_joint0_valid ? node_joint0_h : s.heading_deg;
                            park_fill_temps();

                            if (!multi_end) {
                                if (auto* a = find_spline_by_id(primary_id)) {
                                    float L = 0.f, R = 0.f;
                                    spline::fit_spline_to_xy(a->position.x, a->position.y, a->heading_deg,
                                                             hit->x, hit->y, L, R);
                                    if (L < 0.25f) L = 0.25f;
                                    if (max_r > 0.f && std::fabs(R) > max_r) {
                                        const float sign = (R >= 0.f) ? 1.f : -1.f;
                                        R = sign * max_r;
                                        spline::fit_spline_to_xy(a->position.x, a->position.y,
                                                                 a->heading_deg, hit->x, hit->y, L, R);
                                        if (L < 0.25f) L = 0.25f;
                                    }
                                    a->length = L;
                                    a->radius = R;
                                    node_hkeep_apply(primary_id); // (the joint keeps its height)
                                    // no remesh aquí — se hace al final por id (evita doble trabajo)
                                    const auto joint = spline::evaluate_spline(*a, a->length);
                                    jx = joint.x;
                                    jy = joint.y;
                                    jz = joint.z;
                                    jh = joint.heading_rad * (180.f / 3.14159265f);
                                    log::info("[nodo] single-end RR primary=" + std::to_string(primary_id) +
                                              " L=" + std::to_string(L) + " R=" + std::to_string(R) +
                                              " joint=(" + std::to_string(jx) + "," + std::to_string(jy) +
                                              ") jh=" + std::to_string(jh));
                                }
                            } else {
                                // Multi-end: biarc de CADA A (start fijo → joint), no RR simple.
                                // RR de un solo segmento no puede cumplir pos+heading cuando dh es
                                // grande → las otras A solo se "estiraban" y el biarc de B fallaba.
                                if (!node_starter_ids.empty() && node_joint0_valid)
                                    jh = node_joint0_h;
                                jx = hit->x;
                                jy = hit->y;
                                // the joint keeps the height it had (not the ground under the cursor)
                                if (const auto hk = node_hkeep.find(primary_id); hk != node_hkeep.end()) jz = hk->second.second;
                                else jz = hit->z;
                                for (std::size_t ei = 0; ei < node_ender_ids.size(); ++ei) {
                                    const std::int32_t eid = node_ender_ids[ei];
                                    auto* en = find_spline_by_id(eid);
                                    if (!en) continue;
                                    const std::filesystem::path keep = en->sli_path;
                                    // Restaurar start fijo del ender (capturado al iniciar G)
                                    if (ei < node_ender_sx.size()) {
                                        en->position.x = node_ender_sx[ei];
                                        en->position.y = node_ender_sy[ei];
                                        en->position.z = node_ender_sz[ei];
                                        en->heading_deg = node_ender_sh[ei];
                                    }
                                    // head_id=0 → origen = start actual del tail; reshape tail
                                    // (+temps) hasta el joint (jx,jy,jh). Solo ids → sin AV.
                                    fill_to_fixed_end(0, eid, jx, jy, jh, max_r, 2);
                                    if (auto* e2 = find_spline_by_id(eid)) {
                                        e2->sli_path = keep;
                                        // No remesh aquí: se hace al final con todos los temps
                                    }
                                    // Restaurar sli de temps recién creados para este ender
                                    for (std::int32_t tid : fill_temp_ids) {
                                        if (auto* ts = find_spline_by_id(tid)) {
                                            if (ts->sli_path.empty()) ts->sli_path = keep;
                                        }
                                    }
                                }
                                // Tras biarcs de As, joint efectivo = evaluate(primary).end
                                // (mejor continuidad de heading que el mouse crudo).
                                if (auto* a = find_spline_by_id(primary_id)) {
                                    const auto je = spline::evaluate_spline(*a, a->length);
                                    jx = je.x;
                                    jy = je.y;
                                    jz = je.z;
                                    jh = je.heading_rad * (180.f / 3.14159265f);
                                }
                            }

                            // Starters: desde joint (pos+heading de primary) → fin fijo de cada B.
                            // head = primary para linkear next/prev del primary; fill solo por ids.
                            for (std::size_t si = 0; si < node_starter_ids.size(); ++si) {
                                if (si >= node_starter_fex.size()) continue;
                                const std::int32_t bid = node_starter_ids[si];
                                auto* b0 = find_spline_by_id(bid);
                                if (!b0) continue;
                                const std::filesystem::path keep = b0->sli_path;
                                // Colocar start de B en el joint actual (después de biarcs A)
                                b0->position.x = jx;
                                b0->position.y = jy;
                                b0->position.z = jz;
                                b0->heading_deg = jh;
                                if (auto* a = find_spline_by_id(primary_id)) {
                                    const auto ae = spline::evaluate_spline(*a, a->length);
                                    log::info("[nodo] pose A id=" + std::to_string(a->id) +
                                              " start=(" + std::to_string(a->position.x) + "," +
                                              std::to_string(a->position.y) + "," +
                                              std::to_string(a->position.z) + ") h=" +
                                              std::to_string(a->heading_deg) + " L=" +
                                              std::to_string(a->length) + " R=" +
                                              std::to_string(a->radius) + " end=(" +
                                              std::to_string(ae.x) + "," + std::to_string(ae.y) +
                                              ") eh=" +
                                              std::to_string(ae.heading_rad * (180.f / 3.14159265f)));
                                }
                                log::info("[nodo] pose B id=" + std::to_string(bid) + " start=(" +
                                          std::to_string(jx) + "," + std::to_string(jy) + "," +
                                          std::to_string(jz) + ") h=" + std::to_string(jh) +
                                          " fe=(" + std::to_string(node_starter_fex[si]) + "," +
                                          std::to_string(node_starter_fey[si]) + ") feh=" +
                                          std::to_string(node_starter_feh[si]));
                                fill_to_fixed_end(primary_id, bid, node_starter_fex[si],
                                                  node_starter_fey[si], node_starter_feh[si], max_r, 2);
                                if (auto* b = find_spline_by_id(bid)) {
                                    b->sli_path = keep;
                                }
                            }
                            // heights back to what they were when the G began (XY moved, the node keeps its height)
                            node_hkeep_apply(primary_id);
                            for (std::int32_t eid : node_ender_ids) node_hkeep_apply(eid);
                            for (std::int32_t bid : node_starter_ids) node_hkeep_apply(bid);
                            // Remesh enders + starters + temps (todo por id, sin refs vivas)
                            {
                                std::unordered_set<std::int32_t> remesh_ids;
                                for (std::int32_t eid : node_ender_ids) remesh_ids.insert(eid);
                                for (std::int32_t bid : node_starter_ids) remesh_ids.insert(bid);
                                for (std::int32_t tid : fill_temp_ids) remesh_ids.insert(tid);
                                remesh_ids.insert(primary_id);
                                log::info("[nodo] G target2 remesh n=" + std::to_string(remesh_ids.size()) +
                                          " temps=" + std::to_string(fill_temp_ids.size()) +
                                          " pool=" + std::to_string(fill_temp_pool.size()) +
                                          " edit_splines=" + std::to_string(edit_splines.size()) +
                                          " primary=" + std::to_string(primary_id));
                                for (std::int32_t id : remesh_ids) {
                                    auto* rs = find_spline_by_id(id);
                                    if (!rs) {
                                        log::warn("[nodo] remesh skip missing id=" + std::to_string(id));
                                        continue;
                                    }
                                    try {
                                        remesh_spline_one(*rs, true, false);
                                    } catch (const std::exception& ex) {
                                        log::error("[nodo] remesh id=" + std::to_string(id) +
                                                   " exception: " + ex.what());
                                    } catch (...) {
                                        log::error("[nodo] remesh id=" + std::to_string(id) +
                                                   " unknown exception");
                                    }
                                }
                                log::info("[nodo] G target2 remesh done");
                            }
                            } catch (const std::exception& ex) {
                                log::error(std::string("[nodo] exception en G target2: ") + ex.what());
                            } catch (...) {
                                log::error("[nodo] exception desconocida en G target2");
                            }
                        } else if (stick && (s.prev_id != 0 || s.next_id != 0)) {
                            const bool fill = panel.imgui_state().spline_fill_chain;
                            // SIMPLE G+fill: move mid rigidly, AA prev→mid, AA mid→fixed end.
                            // No rigid clamp, no multi-walk — those fought each other and limited motion.
                            const std::int32_t sid = s.id;
                            const std::int32_t prev_keep = (chain_fix_prev_id != 0) ? chain_fix_prev_id : s.prev_id;
                            const std::int32_t next_keep = (chain_fix_next_id != 0) ? chain_fix_next_id : s.next_id;

                            // 1) Place mid at cursor (keep L/R/heading from G-start)
                            if (auto* sp = find_spline_by_id(sid)) {
                                sp->length = grab_start_len;
                                sp->radius = grab_start_radius;
                                sp->heading_deg = grab_start_yaw;
                                sp->position.x = hit->x;
                                sp->position.y = hit->y;
                            }

                            if (fill) {
                                // Park (unlink) but keep temps for reuse — avoids mesh flicker
                                park_fill_temps(); // active → pool; fill_temp_ids cleared
                                // 2) AA: end of prev → start of mid
                                if (prev_keep != 0) {
                                    if (auto* prev = find_spline_by_id(prev_keep)) {
                                        if (auto* sp = find_spline_by_id(sid)) {
                                            // Break old link; fill will relink
                                            prev->next_id = 0;
                                            sp->prev_id = 0;
                                            fill_bridge_between(*prev, *sp, *prev, max_r, 2);
                                            // Exact join: mid.start = evaluate(prev-chain tail).end
                                            if (auto* mid = find_spline_by_id(sid)) {
                                                map::SplineInst* tail = nullptr;
                                                if (mid->prev_id != 0) tail = find_spline_by_id(mid->prev_id);
                                                if (!tail) tail = find_spline_by_id(prev_keep);
                                                if (tail) {
                                                    const auto e = spline::evaluate_spline(*tail, tail->length);
                                                    mid->position.x = e.x;
                                                    mid->position.y = e.y;
                                                    mid->position.z = e.z;
                                                    // heading of mid stays (rigid); position exact
                                                }
                                            }
                                        }
                                    }
                                }
                                // 3) AA: end of mid → fixed end of old next (or next.start)
                                if (next_keep != 0) {
                                    if (auto* sp = find_spline_by_id(sid)) {
                                        if (auto* nxt = find_spline_by_id(next_keep)) {
                                            if (chain_fix_next_valid) {
                                                // Bridge mid → a temp tail that ends at fixed pose
                                                // Reuse fill_to_fixed_end (simple biarc path inside)
                                                fill_to_fixed_end(sid, next_keep, chain_fix_next_ex,
                                                                  chain_fix_next_ey, chain_fix_next_eh,
                                                                  max_r, 2);
                                            } else {
                                                // No fixed end: just attach next start to mid end
                                                const auto e = spline::evaluate_spline(*sp, sp->length);
                                                nxt->position.x = e.x;
                                                nxt->position.y = e.y;
                                                nxt->position.z = e.z;
                                                nxt->heading_deg = e.heading_rad * (180.f / 3.14159265f);
                                                sp->next_id = nxt->id;
                                                nxt->prev_id = sp->id;
                                            }
                                        }
                                    }
                                }
                                // Drop pool leftovers not taken by AA this frame
                                purge_unused_fill_temps();
                            } else {
                                // stick without fill (solo pegar cadena):
                                // - Ajustar el joint prev→mid (fit L/R del prev).
                                // - Propagar TODA la cadena siguiente: cada next se coloca
                                //   en el final del anterior (pos + heading del joint).
                                //   No se fija a posiciones absolutas previas ni se insertan
                                //   temps/biarcs; solo se reencadenan next_id / prev_id y se
                                //   arrastra la geometría relativa al final del spline editado.
                                if (auto* sp = find_spline_by_id(sid)) {
                                    if (sp->prev_id != 0) {
                                        if (auto* prev = find_spline_by_id(sp->prev_id)) {
                                            float L = 0.f, R = 0.f;
                                            if (spline::fit_spline_to_end_heading(
                                                    prev->position.x, prev->position.y, prev->heading_deg,
                                                    sp->position.x, sp->position.y, sp->heading_deg, L, R) &&
                                                L >= 0.25f &&
                                                (max_r <= 0.f || std::fabs(R) <= max_r * 1.05f)) {
                                                prev->length = L;
                                                prev->radius = R;
                                            } else {
                                                spline::fit_spline_to_xy(
                                                    prev->position.x, prev->position.y, prev->heading_deg,
                                                    sp->position.x, sp->position.y, L, R);
                                                if (L < 0.25f) L = 0.25f;
                                                prev->length = L;
                                                prev->radius = R;
                                            }
                                            const auto e = spline::evaluate_spline(*prev, prev->length);
                                            sp->position.x = e.x;
                                            sp->position.y = e.y;
                                            sp->position.z = e.z;
                                        }
                                    }
                                    // Propagar toda la cadena forward desde mid
                                    {
                                        std::unordered_set<std::int32_t> seen_fwd;
                                        map::SplineInst* cur = sp;
                                        for (int hop = 0; hop < 256 && cur; ++hop) {
                                            if (!seen_fwd.insert(cur->id).second) break;
                                            if (cur->next_id == 0) break;
                                            map::SplineInst* nxt = find_spline_by_id(cur->next_id);
                                            if (!nxt) break;
                                            // Colocar inicio de next en el final de cur
                                            const auto e = spline::evaluate_spline(*cur, cur->length);
                                            nxt->position.x = e.x;
                                            nxt->position.y = e.y;
                                            nxt->position.z = e.z;
                                            nxt->heading_deg = e.heading_rad * (180.f / 3.14159265f);
                                            // Asegurar links (por si se habían roto)
                                            cur->next_id = nxt->id;
                                            nxt->prev_id = cur->id;
                                            cur = nxt;
                                        }
                                    }
                                }
                            }
                            // Debug dump full chains once every ~15 frames
                            {
                                static int dump_cd = 0;
                                if ((++dump_cd % 15) == 0) {
                                    dump_fill_chain("prev-mid", prev_keep != 0 ? prev_keep : sid, sid);
                                    if (next_keep != 0)
                                        dump_fill_chain("mid-next", sid, next_keep);
                                    log::info("[chain_dbg] fill_temp_ids count=" +
                                              std::to_string(fill_temp_ids.size()));
                                    for (std::int32_t tid : fill_temp_ids) {
                                        if (auto* ts = find_spline_by_id(tid)) {
                                            const auto e = spline::evaluate_spline(*ts, ts->length);
                                            log::info("[chain_dbg] TEMP id=" + std::to_string(tid) +
                                                      " start=(" + std::to_string(ts->position.x) + "," +
                                                      std::to_string(ts->position.y) + ") h=" +
                                                      std::to_string(ts->heading_deg) +
                                                      " L=" + std::to_string(ts->length) +
                                                      " R=" + std::to_string(ts->radius) +
                                                      " end=(" + std::to_string(e.x) + "," +
                                                      std::to_string(e.y) + ")");
                                        } else {
                                            log::info("[chain_dbg] TEMP id=" + std::to_string(tid) + " MISSING");
                                        }
                                    }
                                }
                            }
                            // Preview remesh: toda la cadena tocada (prev real + temps + mid + next…).
                            // Sin fill: también toda la cadena forward (puede ser larga).
                            // Antes solo se remesheaba sp->prev_id (a menudo un TEMP), y el prev
                            // original (L/R ya cambiados) seguía con malla vieja → wireframe mal
                            // hasta el click/PLACE.
                            {
                                std::unordered_set<std::int32_t> remesh_ids;
                                if (prev_keep != 0) remesh_ids.insert(prev_keep);
                                if (next_keep != 0) remesh_ids.insert(next_keep);
                                remesh_ids.insert(sid);
                                for (std::int32_t tid : fill_temp_ids) remesh_ids.insert(tid);
                                // Walk chain from prev_keep (or sid) forward.
                                // Con fill: hasta next_keep / 16 hops (temps cortos).
                                // Sin fill: toda la cadena siguiente (hasta 256).
                                const int max_hops = fill ? 16 : 256;
                                std::int32_t walk = (prev_keep != 0) ? prev_keep : sid;
                                for (int hop = 0; hop < max_hops && walk != 0; ++hop) {
                                    remesh_ids.insert(walk);
                                    auto* w = find_spline_by_id(walk);
                                    if (!w) break;
                                    if (fill && walk == next_keep) break;
                                    walk = w->next_id;
                                }
                                for (std::int32_t id : remesh_ids) {
                                    if (auto* rs = find_spline_by_id(id)) {
                                        set_spline_chunk_offset(rs->id, 0.f, 0.f, 0.f);
                                        remesh_spline_one(*rs, true, false);
                                    }
                                }
                            }
                        } else if ((panel.imgui_state().conform_enabled || (GetAsyncKeyState(VK_MENU) & 0x8000) != 0) &&
                                   conform_drag_apply(s, mx, my, fw, fh, hit->x, hit->y)) {
                            // "Alinear a la spline de abajo" (Alt held, or the inspector switch): laid on the road
                            // under the cursor - heading, radius, heights, gradients, delta H, cant
                            set_spline_chunk_offset(s.id, 0.f, 0.f, 0.f);
                            set_path_rails_offset(s.id, false, s.position.x - grab_mesh_ox,
                                                  s.position.y - grab_mesh_oy);
                            remesh_spline_one(s, true, false);
                        } else {
                            if (conform_drag.sid == s.id) conform_drag.sid = 0; // (Alt let go: a plain move again)
                            apply_spline_follow_xy(s, hit->x, hit->y);
                            rest_live_apply(s); // "Apoyar final" / "Alinear gradientes" seen while moving
                            set_spline_chunk_offset(s.id, s.position.x - grab_mesh_ox,
                                                    s.position.y - grab_mesh_oy);
                            set_path_rails_offset(s.id, false, s.position.x - grab_mesh_ox,
                                                 s.position.y - grab_mesh_oy);
                            remesh_spline(s, true);
                        }
                        // Re-buscar por id: s puede estar invalidado tras fill temps
                        if (auto* sg = find_spline_by_id(grab_sid))
                            set_spline_chunk_offset(sg->id, 0.f, 0.f, 0.f);
                        else
                            log::warn("[nodo] grab end: spline id=" + std::to_string(grab_sid) +
                                      " desapareció (¿realloc/erase?)");
                    }
                    } // normal grab XY
                } else if (edit_mode == EditMode::NewGrab && !new_grab_lock_xy) {
                    float tx = hit->x;
                    float ty = hit->y;
                    bool snapped = false;
                    const bool ctrl_spawn = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                    if (ctrl_spawn) {
                        const float aspect = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                        float wvp_spawn[16]{};
                        camera.build_world_view_proj(aspect, wvp_spawn);
                        // the lane under the mouse first (its end, or anywhere along it); then the ends round about
                        auto lane = lane_snap_find(mx, my, fw, fh, new_spline_draft, true);
                        pick_skip_id = new_spline_draft.id;
                        pick_skip_object = false;
                        const auto pp = lane.ok ? PathEndpointPick{} : pick_path_endpoint_near_mouse(mx, my, fw, fh, wvp_spawn);
                        pick_skip_id = 0;
                        if (lane.ok) {
                            snap_lane_hold(lane);
                            lane_snap_start(new_spline_draft, lane);
                            tx = new_spline_draft.position.x;
                            ty = new_spline_draft.position.y;
                            snapped = true;
                        } else if (pp.valid) {
                            snap_new_start(new_spline_draft, pp);
                            tx = new_spline_draft.position.x; // (it stands where the snap put it, not under the mouse)
                            ty = new_spline_draft.position.y;
                            snapped = true;
                        } else {
                            const int mk = pick_spline_end_marker(mx, my, fw, fh, wvp_spawn);
                            if (mk >= 0) {
                                float tz = 0.f, th = 0.f;
                                const auto& marker = end_markers[static_cast<std::size_t>(mk)];
                                if (marker_pose(marker, tx, ty, tz, th)) {
                                    PathEndpointPick p{};
                                    p.valid = true;
                                    p.owner_id = marker.owner_id;
                                    p.path_index = -1; // (its middle: a street without lanes)
                                    p.is_start = marker.is_start;
                                    p.x = tx, p.y = ty, p.z = tz, p.heading_deg = th;
                                    snap_new_start(new_spline_draft, p);
                                    tx = new_spline_draft.position.x;
                                    ty = new_spline_draft.position.y;
                                    snapped = true;
                                }
                            }
                        }
                    }
                    if (!snapped &&
                        (panel.imgui_state().conform_enabled || (GetAsyncKeyState(VK_MENU) & 0x8000) != 0) &&
                        conform_drag_apply(new_spline_draft, mx, my, fw, fh, tx, ty)) {
                        // N over a road with Alt / "Alinear a la spline de abajo": laid on it from the start
                        set_spline_chunk_offset(new_spline_draft.id, 0.f, 0.f, 0.f);
                        remesh_spline_one(new_spline_draft, true, false);
                        grab_mesh_ox = new_spline_draft.position.x;
                        grab_mesh_oy = new_spline_draft.position.y;
                        grab_mesh_oz = new_spline_draft.position.z;
                    } else if (snapped) {
                        new_spline_draft.position.x = tx;
                        new_spline_draft.position.y = ty;
                        remesh_spline(new_spline_draft, true);
                        grab_mesh_ox = new_spline_draft.position.x; // (made where it stands: no offset on top)
                        grab_mesh_oy = new_spline_draft.position.y;
                        grab_mesh_oz = new_spline_draft.position.z;
                        ui::EditorSplineProps p{};
                        p.valid = true;
                        p.id = new_spline_draft.id;
                        p.sli_name = omsi::path_utf8(new_spline_draft.sli_path.filename());
                        p.z = new_spline_draft.position.z;
                        p.rot = new_spline_draft.heading_deg;
                        p.length = new_spline_draft.length;
                        p.radius = new_spline_draft.radius;
                        p.skew_start = new_spline_draft.skew_start;
                        p.skew_end = new_spline_draft.skew_end;
                        panel.show_spline_fields(p);
                    } else {
                        if (conform_drag.sid == new_spline_draft.id) conform_drag.sid = 0;
                        // (a new street follows the ground from where N was pressed, often over the panel, far from here:
                        //  it kept that height and ended up under the ground)
                        if (spawn_height_mode == SpawnHeightMode::Default)
                            if (const auto g0 = sample_terrain_editor_xy_opt(new_spline_draft.position.x, new_spline_draft.position.y),
                                g1 = sample_terrain_editor_xy_opt(tx, ty); g0 && g1)
                                new_spline_draft.position.z += *g1 - *g0;
                        apply_spline_follow_xy(new_spline_draft, tx, ty);
                        rest_live_apply(new_spline_draft);
                    }
                    set_spline_chunk_offset(new_spline_draft.id, new_spline_draft.position.x - grab_mesh_ox,
                                           new_spline_draft.position.y - grab_mesh_oy,
                                           new_spline_draft.position.z - grab_mesh_oz);
                } else if ((edit_mode == EditMode::GrabLength || edit_mode == EditMode::TrimSpline) &&
                           selected_spline >= 0 &&
                           static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                    auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                    // Robust along: closest point on the curve to the mouse hit.
                    // Analytic atan2 fails / sticks with |R| >> length (near-straight arcs).
                    const float L = (std::max)(s.length, 0.5f);
                    float along = 0.f;
                    {
                        const float dx0 = hit->x - s.position.x;
                        const float dy0 = hit->y - s.position.y;
                        const float rot = s.heading_deg * (3.14159265f / 180.f);
                        // Fast straight projection as seed
                        along = dx0 * std::sin(rot) + dy0 * std::cos(rot);
                        if (std::abs(s.radius) > 1.e-3f && std::abs(s.radius) < 5000.f) {
                            const float lx = dx0 * std::cos(rot) - dy0 * std::sin(rot);
                            const float ly = dx0 * std::sin(rot) + dy0 * std::cos(rot);
                            const float R = s.radius;
                            const float den = R - lx;
                            if (std::abs(den) > 1.e-4f) {
                                const float ang = std::atan2(ly, den);
                                along = std::abs(R) * std::abs(ang);
                            }
                        }
                        // Always refine by dense closest-point (handles huge R and any curvature)
                        const int nprobe = (std::max)(16, static_cast<int>(std::ceil(L / 0.5f)));
                        float best_d2 = 1.e30f;
                        float best_a = along;
                        for (int i = 0; i <= nprobe; ++i) {
                            const float a = L * static_cast<float>(i) / static_cast<float>(nprobe);
                            const auto p = spline::evaluate_spline(s, a);
                            const float ddx = p.x - hit->x;
                            const float ddy = p.y - hit->y;
                            const float d2 = ddx * ddx + ddy * ddy;
                            if (d2 < best_d2) {
                                best_d2 = d2;
                                best_a = a;
                            }
                        }
                        // Local refine ±1 step
                        const float step = L / static_cast<float>(nprobe);
                        for (float a = best_a - step; a <= best_a + step + 1.e-4f; a += step * 0.25f) {
                            if (a < 0.f || a > L) continue;
                            const auto p = spline::evaluate_spline(s, a);
                            const float ddx = p.x - hit->x;
                            const float ddy = p.y - hit->y;
                            const float d2 = ddx * ddx + ddy * ddy;
                            if (d2 < best_d2) {
                                best_d2 = d2;
                                best_a = a;
                            }
                        }
                        along = best_a;
                    }
                    along = (std::max)(0.5f, along);
                    if (edit_mode == EditMode::TrimSpline) {
                        along = (std::min)(along, grab_start_len);
                        update_trim_preview(s, along);
                    } else {
                        s.length = along;
                        remesh_spline(s, true);
                    }
                } else if (edit_mode == EditMode::Radius && selected_spline >= 0 &&
                           static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                    auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                    const float rot = s.heading_deg * (3.14159265f / 180.f);
                    const float dx = hit->x - s.position.x;
                    const float dy = hit->y - s.position.y;
                    const float local_x = dx * std::cos(rot) - dy * std::sin(rot);
                    const float local_y = dx * std::sin(rot) + dy * std::cos(rot);
                    // Circle through start tangent + mouse; length fixed.
                    if (std::abs(local_x) > 0.05f) {
                        s.radius = (local_x * local_x + local_y * local_y) / (2.f * local_x);
                        if (std::abs(s.radius) < 0.05f) s.radius = 0.f;
                    } else {
                        s.radius = 0.f;
                    }
                    s.length = grab_start_len;
                    remesh_spline(s, true);
                } else if (edit_mode == EditMode::Rotate) {
                    if (sco_path_edit.rotating && sco_path_edit.sel >= 0) {
                        apply_sco_path_hit(hit->x, hit->y, hit->z);
                    } else {
                    const bool snap90 = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                    auto snap_yaw = [&](float free_deg) {
                        if (!snap90) return free_deg;
                        // 90 deg steps relative to rotation at R-press (not tile axes).
                        float rel = free_deg - grab_start_yaw;
                        while (rel > 180.f) rel -= 360.f;
                        while (rel < -180.f) rel += 360.f;
                        const float step = std::round(rel / 90.f) * 90.f;
                        return grab_start_yaw + step;
                    };
                    auto snap_delta = [&](float free_delta) {
                        if (!snap90) return free_delta;
                        float rel = free_delta;
                        while (rel > 180.f) rel -= 360.f;
                        while (rel < -180.f) rel += 360.f;
                        return std::round(rel / 90.f) * 90.f;
                    };
                    if (group_rotate_active && !group_grab_index.empty()) {
                        const float dx = hit->x - group_pivot_x;
                        const float dy = hit->y - group_pivot_y;
                        if (dx * dx + dy * dy > 1.e-4f) {
                            // OMSI heading: 0 = +Y, atan2(x,y). Rotate offsets around group pivot.
                            const float ang = std::atan2(dx, dy) * (180.f / 3.14159265f);
                            if (!group_rot_have_ref) {
                                group_rot_ref_deg = ang;
                                group_rot_have_ref = true;
                            } else {
                                float delta = snap_delta(ang - group_rot_ref_deg);
                                const float rad = delta * (3.14159265f / 180.f);
                                const float c = std::cos(rad);
                                const float s = std::sin(rad);
                                for (std::size_t i = 0; i < group_grab_index.size(); ++i) {
                                    // Orbit around selection center (not each object's origin).
                                    const float ox = group_off_x[i];
                                    const float oy = group_off_y[i];
                                    // OMSI yaw uses atan2(x,y): rotate offsets with same measure.
                                    const float rx = ox * c + oy * s;
                                    const float ry = -ox * s + oy * c;
                                    if (group_grab_kind[i] == 0) {
                                        auto& o = edit_objects[static_cast<std::size_t>(group_grab_index[i])];
                                        o.position.x = group_pivot_x + rx;
                                        o.position.y = group_pivot_y + ry;
                                        if (i < group_start_yaw.size())
                                            turn_object_yaw(o, group_start_yaw[i] + delta, &group_grab_ids);
                                        sync_object_gpu(o);
                                    } else {
                                        auto& sp = edit_splines[static_cast<std::size_t>(group_grab_index[i])];
                                        sp.position.x = group_pivot_x + rx;
                                        sp.position.y = group_pivot_y + ry;
                                        if (i < group_start_yaw.size())
                                            sp.heading_deg = group_start_yaw[i] + delta;
                                        set_spline_chunk_offset(sp.id, 0.f, 0.f, 0.f);
                                    }
                                }
                                std::unordered_set<std::int32_t> moved;
                                for (std::size_t i = 0; i < group_grab_index.size(); ++i)
                                    if (group_grab_kind[i] != 0)
                                        moved.insert(
                                            edit_splines[static_cast<std::size_t>(group_grab_index[i])].id);
                                after_rotate_spline_ids(moved, true, snap90);
                            }
                        }
                    } else if (!group_rotate_active && selected_object >= 0 &&
                        static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                        auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                        const float dx = hit->x - o.position.x;
                        const float dy = hit->y - o.position.y;
                        if (dx * dx + dy * dy > 1.e-4f) {
                            turn_object_yaw(o, snap_yaw(std::atan2(dx, dy) * (180.f / 3.14159265f)));
                            sync_object_gpu(o);
                        }
                    } else if (selected_spline >= 0 &&
                               static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                        auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                        const float dx = hit->x - s.position.x;
                        const float dy = hit->y - s.position.y;
                        if (dx * dx + dy * dy > 1.e-4f) {
                            s.heading_deg = snap_yaw(std::atan2(dx, dy) * (180.f / 3.14159265f));
                            after_rotate_spline_ids({s.id}, true, snap90);
                        }
                    }
                    adjust_hud.set_current(current_ref_yaw());
                    if (panel.imgui_primary() && adjust_hud_imgui.active && !adjust_hud_imgui.user_editing)
                        adjust_hud_imgui.current = current_ref_yaw();
                    }
                } else if (edit_mode == EditMode::SplineFollow && sco_path_edit.following &&
                           sco_path_edit.sel >= 0) {
                    apply_sco_path_hit(hit->x, hit->y, hit->z);
                } else if (edit_mode == EditMode::SplineFollow && selected_spline >= 0 &&
                           static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                    auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                    float tx = hit->x;
                    float ty = hit->y;
                    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                    const auto lane_end = ctrl ? lane_snap_find(mx, my, fw, fh, s, false) : LaneSnap{};
                    if (ctrl && !lane_end.ok) {
                        const float aspect = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                        float wvp_snap[16]{};
                        camera.build_world_view_proj(aspect, wvp_snap);
                        const auto pp = pick_path_endpoint_near_mouse(mx, my, fw, fh, wvp_snap);
                        if (pp.valid) {
                            float cx = 0.f, cy = 0.f, cz = 0.f, ch = 0.f;
                            if (centerline_at_path_pick(pp, cx, cy, cz, ch)) {
                                tx = cx;
                                ty = cy;
                            }
                        } else {
                            const int mk = pick_spline_end_marker(mx, my, fw, fh, wvp_snap);
                            if (mk >= 0) {
                                float th = 0.f, tz = 0.f;
                                marker_pose(end_markers[static_cast<std::size_t>(mk)], tx, ty, tz, th);
                            }
                        }
                    }
                    if (lane_end.ok) {
                        lane_snap_end(s, lane_end); // its own lane ends on that lane, at its height
                        remesh_spline(s, true);
                    } else if ((panel.imgui_state().conform_enabled || (GetAsyncKeyState(VK_MENU) & 0x8000) != 0) &&
                        conform_rr_apply(s, tx, ty)) {
                        set_spline_chunk_offset(s.id, 0.f, 0.f, 0.f);
                        remesh_spline_one(s, true, false);
                        ui::EditorSplineProps p{};
                        p.valid = true;
                        p.id = s.id;
                        p.sli_name = omsi::path_utf8(s.sli_path.filename());
                        p.z = s.position.z;
                        p.rot = s.heading_deg;
                        p.length = s.length / spline_file_k(s);
                        p.radius = s.radius / spline_file_k(s);
                        p.skew_start = s.skew_start;
                        p.skew_end = s.skew_end;
                        panel.show_spline_fields(p);
                    } else {
                        apply_spline_follow_to_point(s, tx, ty);
                        remesh_spline(s, true);
                    }
                    if (group_sel_spl.size() > 1) {
                        bool same_rot = true;
                        const float href = s.heading_deg;
                        float cx = 0.f, cy = 0.f;
                        int cn = 0;
                        for (int gi : group_sel_spl) {
                            if (gi < 0 || static_cast<std::size_t>(gi) >= edit_splines.size()) continue;
                            const auto& o = edit_splines[static_cast<std::size_t>(gi)];
                            float dh = o.heading_deg - href;
                            while (dh > 180.f) dh -= 360.f;
                            while (dh < -180.f) dh += 360.f;
                            if (std::fabs(dh) > 3.f) same_rot = false;
                            cx += o.position.x;
                            cy += o.position.y;
                            ++cn;
                        }
                        if (cn > 0) {
                            cx /= static_cast<float>(cn);
                            cy /= static_cast<float>(cn);
                        }
                        const float hrad = href * (3.14159265f / 180.f);
                        const float rx = std::cos(hrad);
                        const float ry = -std::sin(hrad);
                        if (same_rot && cn > 1) {
                            float L0 = 0.f, R0 = 0.f;
                            spline::fit_spline_to_xy(cx, cy, href, tx, ty, L0, R0);
                            for (int gi : group_sel_spl) {
                                if (gi < 0 || static_cast<std::size_t>(gi) >= edit_splines.size()) continue;
                                auto& o = edit_splines[static_cast<std::size_t>(gi)];
                                const float lat = (o.position.x - cx) * rx + (o.position.y - cy) * ry;
                                float Ri = R0;
                                float Li = L0;
                                if (std::fabs(R0) > 0.25f) {
                                    Ri = R0 - lat;
                                    if (R0 > 0.f && Ri < 0.35f) Ri = 0.35f;
                                    if (R0 < 0.f && Ri > -0.35f) Ri = -0.35f;
                                    Li = L0 * (std::fabs(Ri) / std::fabs(R0));
                                    if (Li < 0.05f) Li = 0.05f;
                                }
                                o.length = Li;
                                o.radius = Ri;
                                remesh_spline(o, true);
                            }
                        } else {
                            for (int gi : group_sel_spl) {
                                if (gi == selected_spline) continue;
                                if (gi < 0 || static_cast<std::size_t>(gi) >= edit_splines.size()) continue;
                                auto& o = edit_splines[static_cast<std::size_t>(gi)];
                                o.length = s.length;
                                o.radius = s.radius;
                                remesh_spline(o, true);
                            }
                        }
                    }
                    update_spline_panel_live(static_cast<std::size_t>(selected_spline));
                } else if (edit_mode == EditMode::NewFollow) {
                    float new_len = new_spline_draft.length;
                    float new_r = new_spline_draft.radius;
                    spline::fit_spline_to_xy(new_spline_draft.position.x, new_spline_draft.position.y,
                                             new_spline_draft.heading_deg, hit->x, hit->y, new_len, new_r);
                    // laid on a road by the first step: the end follows the road (length up to the cursor); off the
                    // road (or no deck any more) it follows the cursor as usual - it stood still and only Esc helped
                    if (!(conform_drag.sid == new_spline_draft.id &&
                          conform_follow_apply(new_spline_draft, hit->x, hit->y))) {
                        new_spline_draft.length = new_len;
                        new_spline_draft.radius = new_r;
                        end_in_mesh_apply(new_spline_draft);
                        rest_live_apply(new_spline_draft);
                    }
                    set_spline_chunk_offset(new_spline_draft.id, 0.f, 0.f); // (remeshed in place: no grab offset)
                    remesh_spline(new_spline_draft, true);
                    ui::EditorSplineProps p{};
                    p.valid = true;
                    p.id = new_spline_draft.id;
                    p.sli_name = omsi::path_utf8(new_spline_draft.sli_path.filename());
                    p.z = new_spline_draft.position.z;
                    p.rot = new_spline_draft.heading_deg;
                    p.skew_start = new_spline_draft.skew_start;
                    p.skew_end = new_spline_draft.skew_end;
                    p.length = new_spline_draft.length;
                    p.radius = new_spline_draft.radius;
                    p.start_grad = new_spline_draft.start_grad;
                    p.end_grad = new_spline_draft.end_grad;
                    p.mirror = new_spline_draft.mirror;
                    p.is_spline_h = new_spline_draft.is_spline_h;
                    panel.show_spline_fields(p);
                } else if (edit_mode == EditMode::NewScoFollow) {
                    new_sco_draft.position.x = hit->x;
                    new_sco_draft.position.y = hit->y;
                    if (selected_object >= 0 &&
                        static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                        auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                        // Ctrl: onto the end of a street or crossing under the mouse, as when it is moved later
                        PathEndpointPick pp{};
                        if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0 && (GetAsyncKeyState(VK_MENU) & 0x8000) == 0 &&
                            !spline_attach_obj_to_entry.count(o.id)) {
                            float wvp_new[16]{};
                            camera.build_world_view_proj((fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f, wvp_new);
                            pick_skip_id = o.id;
                            pick_skip_object = true;
                            pp = pick_path_endpoint_near_mouse(mx, my, fw, fh, wvp_new);
                            pick_skip_id = 0;
                        }
                        if (snap_piece(nullptr, &o, pp)) {
                        } else if (spline_attach_obj_to_entry.count(o.id))
                            apply_spline_attach_follow_xy(o, hit->x, hit->y);
                        else
                            apply_sco_follow_xy(o, hit->x, hit->y);
                        new_sco_draft = o;
                    }
                    ui::EditorObjectProps p{};
                    p.valid = true;
                    p.id = new_sco_draft.id;
                    p.sco_name = omsi::path_utf8(new_sco_draft.sco_path.filename());
                    p.x = new_sco_draft.position.x;
                    p.y = new_sco_draft.position.y;
                    p.z = new_sco_draft.position.z;
                    p.rot = new_sco_draft.rotation_deg.x;
                    p.varparent_id = new_sco_draft.varparent_id;
                    panel.update_object_live_values(p);
                }
            }
        }

        // LMB short-click: place (grab/rotate) or pick (MMB orbits; coords → framebuffer for HiDPI).
        {
            const bool lmb = edit_test_ground_on ? edit_test_ground_lmb : !over_ui && !bus_drive_active && !spray_owns_lmb && !sv_owns_lmb && !bng_ter_owns_lmb && !bus_ed_owns_lmb &&
                             !(camera.fly_mode && (GetAsyncKeyState(VK_MENU) & 0x8000) != 0 && edit_mode != EditMode::Mesh) &&
                             glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
            float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            edit_test_ground_mouse(mx, my, fw, fh); // (only with FEDITOR_EDIT_TEST=suelo)
            if (!lmb) ground_stroke_dead = false;
            // (the click that drops a paste or ends a marquee is not a stroke: with the terrain tool on it also painted,
            //  and one paste left two undo steps)
            if (lmb && !lmb_was && marquee.phase != MarqueePhase::None) ground_stroke_dead = true;
            if (lmb && !lmb_was) {
                lmb_down_x = mx;
                lmb_down_y = my;
                paint_drag_last_rail = -1;
                {
                    const bool ctrl_log = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                    editor_log::event("CLICK_DOWN",
                                      "mx=" + std::to_string(static_cast<int>(mx)) + " my=" +
                                          std::to_string(static_cast<int>(my)) + " tool=" +
                                          std::to_string(static_cast<int>(ev.tool)) + " ctrl=" +
                                          (ctrl_log ? "1" : "0") + " over_ui=" + (over_ui ? "1" : "0") + " | " +
                                          session_state());
                }
                // Recuadro / Lazo / Círculo stay armed: while G / R / height is running the click confirms it
                // (release below), it must not start another box
                if (marquee.phase == MarqueePhase::Select && edit_mode == EditMode::None) {
                    marquee.dragging = true;
                    marquee.sx0 = mx;
                    marquee.sy0 = my;
                    marquee.sx1 = mx;
                    marquee.sy1 = my;
                    if (sel_shape == SelShapeMode::Lasso || sel_shape == SelShapeMode::Circle) {
                        sel_lasso_pts.clear();
                        sel_lasso_pts.push_back({mx, my});
                        sel_lasso_drawing = (sel_shape == SelShapeMode::Lasso);
                        sel_circle_brush_upto = 0;
                    }
                    update_marquee_box(fw, fh, nullptr);
                    editor_log::event(
                        "SHIFT_S_DRAG_START",
                        "mx=" + std::to_string(static_cast<int>(mx)) + " my=" +
                            std::to_string(static_cast<int>(my)) + " intent=" +
                            (marquee.intent == MarqueeIntent::SelectOnly ? "select" : "clone") +
                            " | " + session_state());
                }
            }
            // CPU-based path rail picker: works even when 3D rails are invisible (modern mode),
            // by hit-testing the same centerlines the overlay draws.
            auto pick_path_rail_cpu = [&](float mx, float my, float fw, float fh) -> int {
                const float aspect = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                float wvp[16]{};
                camera.build_world_view_proj(aspect, wvp);
                float best = 16.f * 16.f;
                int best_i = -1;
                for (std::size_t ri = 0; ri < path_rails.size(); ++ri) {
                    const auto& rail = path_rails[ri];
                    if (!rail.alive) continue;
                    if (sco_path_edit.active && !sco_path_edit.aa_mode) {
                        if (!rail.from_object || rail.owner_id != sco_path_edit.object_id) continue;
                    }
                    // Build centerline screen points.
                    if (rail.from_object) {
                        const map::MapObjectInst* obj = nullptr;
                        for (const auto& o : edit_objects)
                            if (o.id == rail.owner_id) { obj = &o; break; }
                        if (!obj) continue;
                        const auto* sco = sco::load_sco(obj->sco_path);
                        const std::vector<sco::ScoPath>* paths = nullptr;
                        if (sco_path_edit.active && sco_path_edit.object_id == obj->id) paths = &sco_path_edit.paths;
                        else if (sco) paths = &sco->paths;
                        if (!paths || rail.path_index < 0 ||
                            static_cast<std::size_t>(rail.path_index) >= paths->size())
                            continue;
                        const auto& p = (*paths)[static_cast<std::size_t>(rail.path_index)];
                        const float th = sco ? (sco::skip_terrain_add(*sco) ? 0.f : sample_terrain_editor_xy(obj->position.x, obj->position.y)) : 0.f;
                        const XMMATRIX world_m = sco ? sco_world_matrix(*obj, nullptr, th, 0.f, 0.f) : XMMatrixIdentity();
                        auto path_len = [](const sco::ScoPath& pp) {
                            float plen = std::abs(pp.length);
                            if (std::abs(pp.radius) > 0.001f && plen > 0.001f && plen <= 360.f && plen / std::abs(pp.radius) > 3.2f)
                                plen = std::abs(pp.radius) * plen * (3.14159265f / 180.f);
                            return (std::max)(0.05f, plen);
                        };
                        const float len = path_len(p);
                        const int steps = 16;
                        float prev_sx = 0.f, prev_sy = 0.f;
                        bool have = false;
                        for (int k = 0; k <= steps; ++k) {
                            map::SplineInst mini = sco::sco_path_to_spline_inst(p);
                            mini.length = len;
                            const auto lp = spline::evaluate_spline(mini, (std::clamp)(len * static_cast<float>(k) / static_cast<float>(steps), 0.f, len), 0.f, 0.f);
                            DirectX::XMFLOAT3 w{};
                            DirectX::XMStoreFloat3(&w, xform_point(world_m, lp.x, lp.y, lp.z));
                            float sx = 0.f, sy = 0.f;
                            if (!world_to_screen(w.x, w.y, w.z + 0.06f, 0.f, 0.f, fw, fh, wvp, sx, sy)) { have = false; continue; }
                            if (have) {
                                // seg distance
                                const float vx = sx - prev_sx, vy = sy - prev_sy;
                                const float wx = mx - prev_sx, wy = my - prev_sy;
                                const float L = vx * vx + vy * vy;
                                float t = L > 1.e-6f ? (wx * vx + wy * vy) / L : 0.f;
                                t = (std::clamp)(t, 0.f, 1.f);
                                const float dx = wx - vx * t, dy = wy - vy * t;
                                const float d2 = dx * dx + dy * dy;
                                if (d2 < best) { best = d2; best_i = static_cast<int>(ri); }
                            }
                            prev_sx = sx; prev_sy = sy; have = true;
                        }
                    } else {
                        const map::SplineInst* sp = nullptr;
                        for (const auto& s : edit_splines)
                            if (s.id == rail.owner_id) { sp = &s; break; }
                        if (!sp) continue;
                        const auto def = spline::load_sli(sp->sli_path);
                        if (!def || rail.path_index < 0 ||
                            static_cast<std::size_t>(rail.path_index) >= def->paths.size())
                            continue;
                        const auto& pp = def->paths[static_cast<std::size_t>(rail.path_index)];
                        const float half = (std::max)(0.15f, static_cast<float>(pp.width) * 0.5f);
                        const int stt = 16;
                        float prev_sx = 0.f, prev_sy = 0.f;
                        bool have = false;
                        for (int k = 0; k <= stt; ++k) {
                            const float along = sp->length * static_cast<float>(k) / static_cast<float>(stt);
                            const auto c = spline::evaluate_spline(*sp, along, pp.lateral, spline::path_shown_height(*def, pp));
                            float sx = 0.f, sy = 0.f;
                            if (!world_to_screen(c.x, c.y, c.z + 0.06f, 0.f, 0.f, fw, fh, wvp, sx, sy)) { have = false; continue; }
                            if (have) {
                                const float vx = sx - prev_sx, vy = sy - prev_sy;
                                const float wx = mx - prev_sx, wy = my - prev_sy;
                                const float L = vx * vx + vy * vy;
                                float t = L > 1.e-6f ? (wx * vx + wy * vy) / L : 0.f;
                                t = (std::clamp)(t, 0.f, 1.f);
                                const float dx = wx - vx * t, dy = wy - vy * t;
                                const float d2 = dx * dx + dy * dy;
                                if (d2 < best) { best = d2; best_i = static_cast<int>(ri); }
                            }
                            prev_sx = sx; prev_sy = sy; have = true;
                        }
                    }
                }
                if (best_i >= 0 && best <= 16.f * 16.f) return best_i;
                return -1;
            };

            // Click-edge + drag paint (OMSI): apply rule on click and swipe across paths.
            static bool lmb_was_paint = false;
            const bool lmb_edge = lmb && !lmb_was_paint;
            if (lmb_edge) traffic_press_undo = traffic_press_changed = false;
            if (lmb && !ground_stroke_dead && ev.tool == ui::EditorTool::TrafficRules && show_path_rails &&
                edit_mode == EditMode::None) {
                const int rail = pick_path_rail_cpu(mx, my, fw, fh);
                if (rail >= 0 && (lmb_edge || rail != paint_drag_last_rail)) {
                    // One undo step per click / swipe (Ctrl+Z in Traffic Rules reverts the last paint), also of one that
                    // started beside the paths.
                    if (!traffic_press_undo && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
                        push_undo("traffic_paint");
                        traffic_press_undo = true;
                    }
                    if (paint_path_rail_fast(rail)) paint_drag_last_rail = rail;
                    else panel.set_status(omsi::ui::i18n::tr_lit("Paint failed: rail=") + std::to_string(rail));
                } else if (rail < 0) {
                    panel.set_status(omsi::ui::i18n::tr_lit("No path under cursor"));
                }
            }
            if (!lmb && lmb_was_paint && traffic_press_undo && !traffic_press_changed && !undo_stack.empty() && redo_stack.empty() &&
                undo_stack.back().action == "traffic_paint")
                pop_undo("traffic_same"); // (what could be redone comes back with it)
            if (!lmb) { paint_drag_last_rail = -1; lmb_was_paint = false; }
            else lmb_was_paint = true;
            // Terrain vertex edit: click/drag a vertex handle to raise/lower it precisely.
            if (ev.tool == ui::EditorTool::Terrain && edit_mode == EditMode::None && !view_only &&
                panel.imgui_state().terrain_vertex_edit && panel.imgui_state().terrain_active_sub == 0) {
                static bool vwas = false;
                terrain_vertex.hover_field = -1;
                if (const auto vhit = camera.hit_ground_xy(mx, my, fw, fh)) {
                    for (std::size_t fi = 0; fi < terrain_fields.size(); ++fi) {
                        auto& tf = terrain_fields[fi];
                        const float lx = vhit->x - tf.rel_x, ly = vhit->y - tf.rel_y;
                        if (lx < 0.f || ly < 0.f || lx > tf.size_m || ly > tf.size_m) continue;
                        const float step = tf.size_m / 60.f;
                        const int ix = (std::clamp)((int)std::lround(lx / step), 0, 60);
                        const int iy = (std::clamp)((int)std::lround(ly / step), 0, 60);
                        terrain_vertex.hover_field = (int)fi;
                        terrain_vertex.hover_ix = ix;
                        terrain_vertex.hover_iy = iy;
                        if (lmb && !vwas) {
                            auto& heights = !tf.heights_base.empty() ? tf.heights_base : tf.heights;
                            if (heights.size() == static_cast<std::size_t>(61 * 61)) {
                                terrain_vertex_pushed = false;
                                terrain_vertex.field = (int)fi;
                                terrain_vertex.ix = ix;
                                terrain_vertex.iy = iy;
                                terrain_vertex.start_h = heights[static_cast<std::size_t>(iy) * 61 + ix];
                                terrain_vertex.start_my = my;
                                terrain_vertex.dragging = true;
                            }
                        }
                        break;
                    }
                }
                if (lmb && terrain_vertex.dragging && terrain_vertex.field >= 0 &&
                    terrain_vertex.field < static_cast<int>(terrain_fields.size())) {
                    auto& sf = terrain_fields[static_cast<std::size_t>(terrain_vertex.field)];
                    auto& heights = !sf.heights_base.empty() ? sf.heights_base : sf.heights;
                    if (heights.size() == static_cast<std::size_t>(61 * 61)) {
                        const float nh = terrain_vertex.start_h + (terrain_vertex.start_my - my) * 0.02f;
                        if (nh != heights[static_cast<std::size_t>(terrain_vertex.iy) * 61 + terrain_vertex.ix]) {
                            if (!terrain_vertex_pushed) push_terrain_undo("terrain_vertex"); // (a click that moves nothing is no step)
                            terrain_vertex_pushed = true;
                            const float vstep = sf.size_m / 60.f;
                            const float vx = sf.rel_x + terrain_vertex.ix * vstep, vy = sf.rel_y + terrain_vertex.iy * vstep;
                            // on a border the tiles beside have the same point: moved alone it opened a gap
                            for (auto& tf : terrain_fields) {
                                auto& hs = !tf.heights_base.empty() ? tf.heights_base : tf.heights;
                                if (hs.size() != static_cast<std::size_t>(61 * 61) || tf.size_m < 1.f) continue;
                                const float s = tf.size_m / 60.f, fx = (vx - tf.rel_x) / s, fy = (vy - tf.rel_y) / s;
                                const int ix = static_cast<int>(std::lround(fx)), iy = static_cast<int>(std::lround(fy));
                                if (ix < 0 || iy < 0 || ix > 60 || iy > 60 || std::fabs(fx - ix) > 0.1f || std::fabs(fy - iy) > 0.1f) continue;
                                hs[static_cast<std::size_t>(iy) * 61 + static_cast<std::size_t>(ix)] = nh;
                                restamp_terrain_field(tf);
                                refresh_terrain_gpu_from_memory(tf);
                                ground_moving.insert(tile_key(tf.grid_x, tf.grid_y));
                                terrain_dirty_tiles.insert(tile_key(tf.grid_x, tf.grid_y));
                                mark_tile_dirty(tf.grid_x, tf.grid_y);
                            }
                        }
                    }
                } else if (!lmb) {
                    terrain_vertex.dragging = false;
                }
                // Draw EVERY vertex of the current tile (wireframe + nodes) so heights can be adjusted comfortably.
                {
                    int vf = terrain_vertex.dragging ? terrain_vertex.field : terrain_vertex.hover_field;
                    if (vf < 0 || vf >= static_cast<int>(terrain_fields.size())) {
                        vf = -1;
                        for (std::size_t fi = 0; fi < terrain_fields.size(); ++fi) {
                            const auto& tf = terrain_fields[fi];
                            const float lx = camera.target_x - tf.rel_x, ly = camera.target_y - tf.rel_y;
                            if (lx >= 0.f && ly >= 0.f && lx <= tf.size_m && ly <= tf.size_m) { vf = static_cast<int>(fi); break; }
                        }
                    }
                    if (vf >= 0) early_draws.push_back([&, vf, fw, fh] {
                        if (vf >= static_cast<int>(terrain_fields.size())) return;
                        const auto& tf = terrain_fields[static_cast<std::size_t>(vf)];
                        const auto& hs = tf.heights.size() == static_cast<std::size_t>(61 * 61) ? tf.heights : tf.heights_base;
                        if (hs.size() == static_cast<std::size_t>(61 * 61)) {
                            const float asp = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                            float wvp_v[16]{};
                            camera.build_world_view_proj(asp, wvp_v);
                            const ImVec2 disp = ImGui::GetIO().DisplaySize;
                            const float kx = disp.x / (std::max)(1.f, fw), ky = disp.y / (std::max)(1.f, fh);
                            ImDrawList* dl = ImGui::GetBackgroundDrawList();
                            const float step = tf.size_m / 60.f;
                            static std::vector<ImVec2> scr;
                            static std::vector<char> ok;
                            scr.assign(61 * 61, ImVec2(0.f, 0.f));
                            ok.assign(61 * 61, 0);
                            for (int iy = 0; iy < 61; ++iy)
                                for (int ix = 0; ix < 61; ++ix) {
                                    float sx = 0.f, sy = 0.f;
                                    const std::size_t i = static_cast<std::size_t>(iy) * 61 + ix;
                                    if (world_to_screen(tf.rel_x + ix * step, tf.rel_y + iy * step, hs[i] + 0.03f, 0.f, 0.f,
                                                        fw, fh, wvp_v, sx, sy)) {
                                        scr[i] = ImVec2(sx * kx, sy * ky);
                                        ok[i] = (sx > -50.f && sx < fw + 50.f && sy > -50.f && sy < fh + 50.f) ? 1 : 0;
                                    }
                                }
                            const ImU32 line_col = IM_COL32(120, 220, 255, 90);
                            for (int iy = 0; iy < 61; ++iy)
                                for (int ix = 0; ix < 61; ++ix) {
                                    const std::size_t i = static_cast<std::size_t>(iy) * 61 + ix;
                                    if (!ok[i]) continue;
                                    if (ix + 1 < 61 && ok[i + 1]) dl->AddLine(scr[i], scr[i + 1], line_col, 1.f);
                                    if (iy + 1 < 61 && ok[i + 61]) dl->AddLine(scr[i], scr[i + 61], line_col, 1.f);
                                }
                            for (std::size_t i = 0; i < scr.size(); ++i)
                                if (ok[i]) dl->AddCircleFilled(scr[i], 2.6f, IM_COL32(255, 255, 255, 210), 6);
                            auto mark = [&](int ix, int iy, ImU32 col, float r) {
                                if (ix < 0 || iy < 0 || ix > 60 || iy > 60) return;
                                const std::size_t i = static_cast<std::size_t>(iy) * 61 + ix;
                                if (ok[i]) dl->AddCircleFilled(scr[i], r, col, 12);
                            };
                            if (terrain_vertex.hover_field == vf) mark(terrain_vertex.hover_ix, terrain_vertex.hover_iy, IM_COL32(255, 235, 60, 255), 6.f);
                            if (terrain_vertex.dragging && terrain_vertex.field == vf) mark(terrain_vertex.ix, terrain_vertex.iy, IM_COL32(255, 70, 50, 255), 7.f);
                        }
                    });
                }
                vwas = lmb;
            }
            // Terrain -> Zona real: the outline of what is to be generated.
            if (ev.tool == ui::EditorTool::Terrain && edit_mode == EditMode::None && panel.imgui_state().terrain_active_sub == 3 && !cfg.beamng) {
                camera.ground_z = camera.target_z;
                std::optional<ui::zone_tool::XY> at;
                if (const auto hit = camera.hit_ground_xy(mx, my, fw, fh)) at = ui::zone_tool::XY{hit->x, hit->y};
                ui::zone_tool::mouse(at, lmb, over_ui);
                ui::zone_tool::paint(camera.target_x, camera.target_y, draw_ground_poly, [&](float x, float y, float r, std::uint32_t col) {
                    early_draws.push_back([&, x, y, r, col, fw, fh] {
                        float sx = 0.f, sy = 0.f, wvp_[16]{};
                        camera.build_world_view_proj((fh > 0.f) ? fw / fh : 16.f / 9.f, wvp_);
                        if (!world_to_screen(x, y, sample_terrain_editor_xy(x, y) + 0.3f, 0.f, 0.f, fw, fh, wvp_, sx, sy)) return;
                        const ImVec2 disp = ImGui::GetIO().DisplaySize;
                        const ImVec2 p(sx * disp.x / (std::max)(1.f, fw), sy * disp.y / (std::max)(1.f, fh));
                        auto* dl = ImGui::GetBackgroundDrawList();
                        dl->AddCircleFilled(p, r + 1.5f, IM_COL32(0, 0, 0, 170), 10);
                        dl->AddCircleFilled(p, r, col, 10);
                    });
                });
            }
            // Terrain lasso paint/erase of the selected ground layer (freehand polygon).
            if (ev.tool == ui::EditorTool::Terrain && edit_mode == EditMode::None && !view_only &&
                panel.imgui_state().terrain_lasso && panel.imgui_state().terrain_active_sub == 2) {
                static bool lasso_was = false;
                camera.ground_z = camera.target_z;
                const auto hit = camera.hit_ground_xy(mx, my, fw, fh);
                if (hit && !terrain_lasso_drawing && !over_ui)
                    draw_ground_ring(hit->x, hit->y, 0.6f, false, IM_COL32(120, 220, 255, 240), IM_COL32(120, 220, 255, 90));
                if (lmb && !lasso_was) {
                    terrain_lasso_pts.clear();
                    terrain_lasso_drawing = true;
                    if (hit) terrain_lasso_pts.emplace_back(hit->x, hit->y);
                } else if (lmb && terrain_lasso_drawing) {
                    if (hit && (terrain_lasso_pts.empty() ||
                                std::hypot(hit->x - terrain_lasso_pts.back().first,
                                           hit->y - terrain_lasso_pts.back().second) > 1.0f))
                        terrain_lasso_pts.emplace_back(hit->x, hit->y);
                } else if (!lmb && lasso_was && terrain_lasso_drawing) {
                    terrain_lasso_drawing = false;
                    if (terrain_lasso_pts.size() >= 3) {
                        ui::TerrainBrushUi brush{};
                        panel.terrain_paint_brush(brush);
                        const int layer = brush.ground_layer;
                        if (layer < 1) {
                            panel.set_status(omsi::ui::i18n::tr_lit("Lazo: elegi capa >=1 (capa 0 = pasto base)"));
                        } else {
                            const bool rubber = panel.imgui_state().terrain_lasso_action == 1;
                            int tiles_done = 0;
                            bool lasso_undo = false;
                            for (auto& tf : terrain_fields) {
                                std::vector<std::pair<float, float>> local;
                                local.reserve(terrain_lasso_pts.size());
                                float lx0 = 1e30f, ly0 = 1e30f, lx1 = -1e30f, ly1 = -1e30f;
                                for (const auto& pt : terrain_lasso_pts) {
                                    const float lx = pt.first - tf.rel_x;
                                    const float ly = pt.second - tf.rel_y;
                                    local.emplace_back(lx, ly);
                                    lx0 = (std::min)(lx0, lx), ly0 = (std::min)(ly0, ly), lx1 = (std::max)(lx1, lx), ly1 = (std::max)(ly1, ly);
                                }
                                // (what it reaches, not only where its line runs: a tile all inside it was left out)
                                if (lx1 < 0.f || ly1 < 0.f || lx0 > tf.size_m || ly0 > tf.size_m) continue;
                                auto map_path = find_tile_path(tf.grid_x, tf.grid_y);
                                if (cfg.workspace)
                                    map_path = map::workspace_tile_map_for_read(&*cfg.workspace, map_path);
                                if (map_path.empty()) continue;
                                auto was = layer_file_now(tf.grid_x, tf.grid_y, map_path, editor::ground_layer_mask_path(map_path, layer));
                                if (!editor::paint_omsi_ground_layer_mask_polygon(map_path, layer, tf.size_m, local,
                                                                                  rubber))
                                    continue;
                                if (!lasso_undo) push_undo("terrain_layer_lasso"); // (only when it did change something)
                                lasso_undo = true;
                                keep_layer_file(std::move(was));
                                const auto paint = editor::bake_ground_layer_paint_bmp(
                                    map_path, cfg.global.ground_textures, cfg.omsi_root, tf.size_m, 512);
                                if (!paint.empty()) renderer.invalidate_texture_path(paint);
                                reload_terrain_gpu_tile(tf.grid_x, tf.grid_y);
                                ++tiles_done;
                            }
                            panel.set_status(std::string(rubber ? omsi::ui::i18n::tr_lit("Lazo: capa borrada") : omsi::ui::i18n::tr_lit("Lazo: capa pintada")) +
                                             (tiles_done ? "" : omsi::ui::i18n::tr_lit(" (sin tile)")));
                        }
                    }
                    terrain_lasso_pts.clear();
                }
                lasso_was = lmb;
            }
            // ---- Terrain: "Ajustar a SLI/SCO" (FitMesh) and the "Pick altura" eyedropper ----
            // FitMesh: no brush ring; the .sli / .sco under the mouse lights up and a click fits the terrain under
            // THAT one (the spline's line, the object's footprint), with the brush size as the soft margin.
            // Pick altura: a red dot sits on the terrain under the mouse; a click copies its height into
            // "Altura fija" (and switches to that mode).
            {
                static std::int32_t s_fit_hov_spl = 0, s_fit_hov_obj = 0;
                static bool s_fit_lmb_was = false;
                auto& tst = panel.imgui_state();
                const bool terr_tool = !over_ui && ev.tool == ui::EditorTool::Terrain && edit_mode == EditMode::None &&
                                       !view_only && !tst.terrain_vertex_edit &&
                                       tst.terrain_active_sub == 0;
                const bool fit_mode = terr_tool && tst.terrain_brush.mode == ui::TerrainBrushModeUi::FitMesh &&
                                      !tst.terrain_pick_height;
                auto tint = [&](bool spl, std::int32_t id, float amt) {
                    if (id == 0) return;
                    if (spl) {
                        if (auto* g = find_spline_gpu(id))
                            for (const auto c : g->chunks) renderer.set_chunk_highlight(c, amt, 0.35f, 0.85f, 1.f);
                    } else {
                        for (const auto& sp : scene_places)
                            if (sp.alive && sp.object_id == id) renderer.set_chunk_highlight(sp.chunk, amt, 0.35f, 0.85f, 1.f);
                    }
                };
                std::int32_t hov_spl = 0, hov_obj = 0;
                float wvp_fit[16]{};
                camera.build_world_view_proj((fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f, wvp_fit);
                if (fit_mode) {
                    const int si = pick_spline_index(mx, my, fw, fh, wvp_fit);
                    if (si >= 0 && static_cast<std::size_t>(si) < edit_splines.size()) {
                        hov_spl = edit_splines[static_cast<std::size_t>(si)].id;
                    } else {
                        const int oi = pick_object_index(mx, my, fw, fh, wvp_fit);
                        if (oi >= 0 && static_cast<std::size_t>(oi) < edit_objects.size())
                            hov_obj = edit_objects[static_cast<std::size_t>(oi)].id;
                    }
                    if (!hov_spl && !hov_obj) {
                        // (the GPU pick finds nothing in the Terrain tool sometimes): the spline line / object
                        // nearest to the ground point under the mouse
                        camera.ground_z = camera.target_z;
                        if (const auto gh = camera.hit_ground_xy(mx, my, fw, fh)) {
                            float best = 4.f * 4.f;
                            for (const auto& s : edit_splines) {
                                const float dx0 = s.position.x - gh->x, dy0 = s.position.y - gh->y;
                                if (dx0 * dx0 + dy0 * dy0 > (s.length + 6.f) * (s.length + 6.f)) continue;
                                for (float a = 0.f; a <= s.length + 1e-3f; a += 1.f) {
                                    const auto e = spline::evaluate_spline(s, (std::min)(a, s.length));
                                    const float d = (e.x - gh->x) * (e.x - gh->x) + (e.y - gh->y) * (e.y - gh->y);
                                    if (d < best) {
                                        best = d;
                                        hov_spl = s.id;
                                    }
                                }
                            }
                            if (!hov_spl) {
                                float bo = 3.f * 3.f;
                                for (const auto& o : edit_objects) {
                                    const float d = (o.position.x - gh->x) * (o.position.x - gh->x) +
                                                    (o.position.y - gh->y) * (o.position.y - gh->y);
                                    if (d < bo) {
                                        bo = d;
                                        hov_obj = o.id;
                                    }
                                }
                            }
                        }
                    }
                    static std::int32_t s_fit_status_id = -1;
                    const std::int32_t sid_now = hov_spl ? hov_spl : (hov_obj ? -hov_obj - 2 : 0);
                    if (sid_now != s_fit_status_id) {
                        s_fit_status_id = sid_now;
                        panel.set_status(hov_spl   ? omsi::ui::i18n::tr_lit("Ajustar a SLI: click = terreno bajo esta spline")
                                         : hov_obj ? omsi::ui::i18n::tr_lit("Ajustar a SCO: click = terreno bajo este objeto")
                                                   : omsi::ui::i18n::tr_lit("Ajustar a SLI/SCO: pasa el mouse sobre una spline u objeto"));
                    }
                }
                if (hov_spl != s_fit_hov_spl || hov_obj != s_fit_hov_obj) {
                    tint(true, s_fit_hov_spl, 0.f);
                    tint(false, s_fit_hov_obj, 0.f);
                    s_fit_hov_spl = hov_spl;
                    s_fit_hov_obj = hov_obj;
                }
                tint(true, hov_spl, 0.55f);
                tint(false, hov_obj, 0.55f);
                if (fit_mode && (hov_spl || hov_obj) && hand_cursor) glfwSetCursor(window, hand_cursor);
                const bool click = lmb && !s_fit_lmb_was;
                s_fit_lmb_was = lmb;
                if (fit_mode && click && (hov_spl || hov_obj)) {
                    // samples (x, y, z) of what the terrain must meet
                    std::vector<std::array<float, 3>> pts;
                    float core = 0.f;
                    ui::TerrainBrushUi fb{};
                    panel.terrain_paint_brush(fb);
                    const float margin = (std::max)(1.f, fb.brush_size_m);
                    if (hov_spl) {
                        for (const auto& s : edit_splines) {
                            if (s.id != hov_spl) continue;
                            for (float a = 0.f; a <= s.length + 1e-3f; a += 0.5f) {
                                const auto e = spline::evaluate_spline(s, (std::min)(a, s.length));
                                pts.push_back({e.x, e.y, e.z});
                            }
                            core = (std::max)(1.5f, margin * 0.5f); // half the road
                            break;
                        }
                    } else {
                        for (const auto& o : edit_objects) {
                            if (o.id != hov_obj) continue;
                            bool abs_z = false;
                            if (const auto sc = cached_sco(o.sco_path)) abs_z = sco::skip_terrain_add(*sc);
                            const float bz = abs_z ? o.position.z : sample_terrain_editor_xy(o.position.x, o.position.y) + o.position.z;
                            pts.push_back({o.position.x, o.position.y, bz});
                            core = 2.f;
                            // its footprint: the bounds the distance cull keeps for it
                            if (const auto ds = s_dc_obj_slot.find(o.id); ds != s_dc_obj_slot.end() && ds->second < s_dc_objs.size()) {
                                const auto& bb = s_dc_objs[ds->second].bounds;
                                if (bb.any) {
                                    core = (std::max)(core, 0.5f * (std::max)(bb.max_x - bb.min_x, bb.max_y - bb.min_y));
                                    pts.back()[0] = 0.5f * (bb.min_x + bb.max_x);
                                    pts.back()[1] = 0.5f * (bb.min_y + bb.max_y);
                                }
                            }
                            break;
                        }
                    }
                    if (!pts.empty()) {
                        bool fit_pushed = false;
                        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                        for (const auto& p : pts) {
                            x0 = (std::min)(x0, p[0]);
                            y0 = (std::min)(y0, p[1]);
                            x1 = (std::max)(x1, p[0]);
                            y1 = (std::max)(y1, p[1]);
                        }
                        const float reach = core + margin;
                        int tiles = 0;
                        for (auto& tf : terrain_fields) {
                            const float size = tf.size_m > 0.01f ? tf.size_m : 300.f;
                            if (x1 + reach < tf.rel_x || x0 - reach > tf.rel_x + size || y1 + reach < tf.rel_y ||
                                y0 - reach > tf.rel_y + size)
                                continue;
                            auto heights = !tf.heights_base.empty() ? tf.heights_base : tf.heights;
                            if (heights.size() < static_cast<std::size_t>(61 * 61)) heights = editor::make_flat_terrain_heights(0.f);
                            const float step = size / 60.f;
                            bool changed = false;
                            for (int yi = 0; yi < 61; ++yi)
                                for (int xi = 0; xi < 61; ++xi) {
                                    const float wx = tf.rel_x + xi * step, wy = tf.rel_y + yi * step;
                                    if (wx < x0 - reach || wx > x1 + reach || wy < y0 - reach || wy > y1 + reach) continue;
                                    float bd = 1e30f, bz = 0.f;
                                    for (const auto& p : pts) {
                                        const float d = (p[0] - wx) * (p[0] - wx) + (p[1] - wy) * (p[1] - wy);
                                        if (d < bd) {
                                            bd = d;
                                            bz = p[2];
                                        }
                                    }
                                    const float d = std::sqrt(bd);
                                    if (d > reach) continue;
                                    float w = d <= core ? 1.f : 1.f - (d - core) / margin;
                                    w = w * w * (3.f - 2.f * w); // smooth falloff
                                    float& h = heights[static_cast<std::size_t>(yi) * 61 + static_cast<std::size_t>(xi)];
                                    const float nh = h * (1.f - w) + (bz - 0.02f) * w;
                                    if (std::fabs(nh - h) > 1e-4f) {
                                        h = nh;
                                        changed = true;
                                    }
                                }
                            if (changed) {
                                if (!fit_pushed) push_terrain_undo("terrain_fit_entity");
                                fit_pushed = true;
                                tf.heights_base = std::move(heights);
                                restamp_terrain_field(tf);
                                ground_moving.insert(tile_key(tf.grid_x, tf.grid_y));
                                terrain_dirty_tiles.insert(tile_key(tf.grid_x, tf.grid_y));
                                mark_tile_dirty(tf.grid_x, tf.grid_y);
                                refresh_terrain_gpu_from_memory(tf);
                                ++tiles;
                            }
                        }
                        panel.set_status(std::string(omsi::ui::i18n::tr_lit("Terreno ajustado a ")) + (hov_spl ? omsi::ui::i18n::tr_lit("la spline") : omsi::ui::i18n::tr_lit("el objeto")) +
                                         (tiles ? "" : omsi::ui::i18n::tr_lit(" (sin tile bajo el)")));
                    }
                }
                // eyedropper
                if (terr_tool && tst.terrain_pick_height) {
                    camera.ground_z = camera.target_z;
                    if (const auto ph = camera.hit_ground_xy(mx, my, fw, fh)) {
                        const float gz = sample_terrain_editor_xy(ph->x, ph->y);
                        float sx = 0.f, sy = 0.f;
                        if (world_to_screen(ph->x, ph->y, gz, 0.f, 0.f, fw, fh, wvp_fit, sx, sy)) {
                            const ImGuiIO& eio = ImGui::GetIO();
                            const float kx = fw > 1.f ? eio.DisplaySize.x / fw : 1.f, ky = fh > 1.f ? eio.DisplaySize.y / fh : 1.f;
                            early_draws.push_back([sx, sy, kx, ky, gz] {
                                ImDrawList* fg = ImGui::GetForegroundDrawList();
                                fg->AddCircleFilled(ImVec2(sx * kx, sy * ky), 6.f, IM_COL32(240, 40, 30, 255));
                                fg->AddCircle(ImVec2(sx * kx, sy * ky), 7.5f, IM_COL32(0, 0, 0, 200), 16, 1.5f);
                                char hb[32];
                                std::snprintf(hb, sizeof(hb), "%.2f m", gz);
                                fg->AddText(ImVec2(sx * kx + 12.f, sy * ky - 8.f), IM_COL32(255, 255, 255, 240), hb);
                            });
                        }
                        if (click) {
                            tst.terrain_brush.set_height = gz;
                            tst.terrain_brush.mode = ui::TerrainBrushModeUi::SetHeight;
                            tst.terrain_pick_height = false;
                            panel.set_status(omsi::ui::i18n::tr_lit("Altura copiada: ") + std::to_string(gz) + omsi::ui::i18n::tr_lit(" m (modo Altura fija)"));
                        }
                    }
                }
            }
            // (the lasso belongs to the Layers tab, the vertices and the eyedropper to the Terrain tab: left switched on
            //  in one tab they used to turn the brush and its ring off in the other)
            const bool terr_brush_on = [&] {
                const auto& ts = panel.imgui_state();
                if (ts.spray_enabled) return false; // (the spray has the mouse: one ring, its own)
                const bool layer_mode = ts.terrain_brush.mode == ui::TerrainBrushModeUi::PaintLayer ||
                                        ts.terrain_brush.mode == ui::TerrainBrushModeUi::RubberLayer;
                if (ts.terrain_active_sub == 2) return layer_mode && !ts.terrain_lasso;
                return ts.terrain_active_sub == 0 && !layer_mode && !ts.terrain_vertex_edit && !ts.terrain_pick_height &&
                       ts.terrain_brush.mode != ui::TerrainBrushModeUi::FitMesh;
            }();
            // Brush cursor: ring draped on the terrain with the brush radius.
            if (!over_ui && ev.tool == ui::EditorTool::Terrain && edit_mode == EditMode::None && !view_only &&
                terr_brush_on) {
                ui::TerrainBrushUi ring_brush{};
                if (panel.terrain_paint_brush(ring_brush)) {
                    camera.ground_z = camera.target_z;
                    if (const auto rh = camera.hit_ground_xy(mx, my, fw, fh))
                        draw_ground_ring(rh->x, rh->y, ring_brush.brush_size_m, ring_brush.square, IM_COL32(255, 235, 120, 230),
                                         IM_COL32(255, 235, 120, 24));
                }
            }
            static bool s_terr_stroke = false; // one undo step for each stroke
            if (!(lmb && ev.tool == ui::EditorTool::Terrain)) s_terr_stroke = false;
            // Terrain brush (heights + OMSI ground-layer paint/rubber -> texture/map/*.map.N.dds).
            // Only the brush of the sub-section that is open acts: heights in Terreno, layer paint in Capas.
            if (lmb && !ground_stroke_dead && ev.tool == ui::EditorTool::Terrain && edit_mode == EditMode::None && !view_only &&
                terr_brush_on) {
                ui::TerrainBrushUi brush{};
                if (panel.terrain_paint_brush(brush)) {
                    camera.ground_z = camera.target_z;
                    if (const auto hit = camera.hit_ground_xy(mx, my, fw, fh)) {
                        // its step, with the first thing it changes (one that changed nothing took what could be redone away)
                        const auto stroke_step = [&](bool layers) {
                            if (std::exchange(s_terr_stroke, true)) return;
                            if (layers) push_undo("terrain_layer");
                            else push_terrain_undo("terrain_brush");
                        };
                        // every tile the brush reaches: at a border only the one under the mouse changed, a step
                        const float reach_b = (std::max)(1.f, brush.brush_size_m);
                        for (auto& tf_b : terrain_fields) {
                            TerrainHeightField* field = &tf_b;
                            const float bx = hit->x - tf_b.rel_x, by = hit->y - tf_b.rel_y;
                            if (bx < -reach_b || by < -reach_b || bx > tf_b.size_m + reach_b || by > tf_b.size_m + reach_b)
                                continue;
                            if (field->heights.empty() && field->heights_base.empty()) continue;
                            const float lx = hit->x - field->rel_x;
                            const float ly = hit->y - field->rel_y;
                            auto map_path = find_tile_path(field->grid_x, field->grid_y);
                            if (cfg.workspace)
                                map_path = map::workspace_tile_map_for_read(&*cfg.workspace, map_path);
                            if (brush.mode == ui::TerrainBrushModeUi::PaintLayer ||
                                brush.mode == ui::TerrainBrushModeUi::RubberLayer) {
                                if (!map_path.empty()) {
                                    const int layer = brush.ground_layer;
                                    EditorSnapshot::LayerFile was;
                                    if (layer >= 1 && !(s_terr_stroke && layer_file_kept(editor::ground_layer_mask_path(map_path, layer))))
                                        was = layer_file_now(field->grid_x, field->grid_y, map_path, editor::ground_layer_mask_path(map_path, layer));
                                    if (layer < 1) {
                                        panel.set_status(
                                            omsi::ui::i18n::tr_lit("Pintar capa: elegi capa >=1 (capa 0 = pasto base OMSI)"));
                                    } else if (editor::paint_omsi_ground_layer_mask(
                                                   map_path, layer, field->size_m, lx, ly, brush.brush_size_m,
                                                   brush.mode == ui::TerrainBrushModeUi::RubberLayer,
                                                   editor::kGroundMaskDefaultPx, 0.5f, 1.f, brush.square)) {
                                        stroke_step(true);
                                        if (!was.file.empty()) keep_layer_file(std::move(was));
                                        const auto paint = editor::bake_ground_layer_paint_bmp(
                                            map_path, cfg.global.ground_textures, cfg.omsi_root, field->size_m,
                                            512);
                                        if (!paint.empty()) renderer.invalidate_texture_path(paint);
                                        reload_terrain_gpu_tile(field->grid_x, field->grid_y);
                                        panel.set_status(
                                            std::string(brush.mode == ui::TerrainBrushModeUi::RubberLayer
                                                            ? "Rubber L"
                                                            : omsi::ui::i18n::tr_lit("Paint L")) +
                                            std::to_string(layer) + " -> " +
                                            omsi::path_utf8(editor::ground_layer_mask_path(map_path, layer).filename()));
                                    }
                                }
                            } else if (brush.mode == ui::TerrainBrushModeUi::FitMesh) {
                                // Raise/lower terrain toward lowest mesh (SCO/SLI) above each sample.
                                stroke_step(false);
                                auto& heights =
                                    !field->heights_base.empty() ? field->heights_base : field->heights;
                                if (heights.size() < static_cast<std::size_t>(61 * 61)) {
                                    heights = editor::make_flat_terrain_heights(0.f);
                                }
                                const float size = field->size_m > 0.01f ? field->size_m : 300.f;
                                const float step = size / 60.f;
                                const float brush_r = std::fmax(step * 0.5f, brush.brush_size_m);
                                const float brush_r2 = brush_r * brush_r;
                                bool changed = false;
                                for (int yi = 0; yi < 61; ++yi) {
                                    for (int xi = 0; xi < 61; ++xi) {
                                        const float px = static_cast<float>(xi) * step;
                                        const float py = static_cast<float>(yi) * step;
                                        const float dx = px - lx;
                                        const float dy = py - ly;
                                        if (dx * dx + dy * dy > brush_r2) continue;
                                        const float wx = field->rel_x + px;
                                        const float wy = field->rel_y + py;
                                        float target = heights[static_cast<std::size_t>(yi) * 61 +
                                                               static_cast<std::size_t>(xi)];
                                        // Sample object bases near this point
                                        for (const auto& o : edit_objects) {
                                            const float odx = o.position.x - wx;
                                            const float ody = o.position.y - wy;
                                            if (odx * odx + ody * ody > 4.f) continue;
                                            target = (std::max)(target, o.position.z - 0.01f);
                                        }
                                        for (const auto& s : edit_splines) {
                                            const float sdx = s.position.x - wx;
                                            const float sdy = s.position.y - wy;
                                            // coarse reject then sample along length
                                            if (sdx * sdx + sdy * sdy >
                                                (s.length + brush_r + 5.f) * (s.length + brush_r + 5.f))
                                                continue;
                                            const float seglen = (std::max)(2.f, s.length / 8.f);
                                            for (float along = 0.f; along <= s.length + 0.01f; along += seglen) {
                                                const auto samp = spline::evaluate_spline(s, along);
                                                const float qx = samp.x - wx;
                                                const float qy = samp.y - wy;
                                                if (qx * qx + qy * qy > 2.25f) continue;
                                                target = (std::max)(target, samp.z - 0.01f);
                                            }
                                        }
                                        float& h = heights[static_cast<std::size_t>(yi) * 61 +
                                                          static_cast<std::size_t>(xi)];
                                        const float t = 1.f - std::sqrt(dx * dx + dy * dy) / brush_r;
                                        const float w = t * t;
                                        const float nh = h * (1.f - w) + target * w;
                                        if (std::fabs(nh - h) > 1.e-4f) {
                                            h = nh;
                                            changed = true;
                                        }
                                    }
                                }
                                if (changed) {
                                    ground_moving.insert(tile_key(field->grid_x, field->grid_y));
                                    field->heights_base = heights;
                                    restamp_terrain_field(*field);
                                    {
    terrain_dirty_tiles.insert(tile_key(field->grid_x, field->grid_y));
    mark_tile_dirty(field->grid_x, field->grid_y);
    refresh_terrain_gpu_from_memory(*field);
}
                                }
                            } else {
                                editor::TerrainBrushMode mode = editor::TerrainBrushMode::Higher;
                                if (brush.mode == ui::TerrainBrushModeUi::Lower)
                                    mode = editor::TerrainBrushMode::Lower;
                                else if (brush.mode == ui::TerrainBrushModeUi::SetHeight)
                                    mode = editor::TerrainBrushMode::SetHeight;
                                if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
                                    glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS) {
                                    if (mode == editor::TerrainBrushMode::Higher)
                                        mode = editor::TerrainBrushMode::Lower;
                                    else if (mode == editor::TerrainBrushMode::Lower)
                                        mode = editor::TerrainBrushMode::Higher;
                                }
                                auto heights = !field->heights_base.empty() ? field->heights_base : field->heights;
                                if (heights.size() < static_cast<std::size_t>(61 * 61)) {
                                    heights = editor::make_flat_terrain_heights(0.f);
                                }
                                // brush.speed is a real rate (m/s at the brush centre), scaled by the frame time so
                                // it does not depend on FPS. Monotonic: double the speed = double the change per second.
                                const float dt_s = (std::clamp)(ImGui::GetIO().DeltaTime, 0.002f, 0.1f);
                                const float amount = (std::max)(0.01f, brush.speed) * dt_s;
                                if (editor::paint_terrain_brush(heights, field->size_m, lx, ly,
                                                                brush.brush_size_m, mode, amount,
                                                                brush.set_height, brush.square)) {
                                    stroke_step(false);
                                    ground_moving.insert(tile_key(field->grid_x, field->grid_y));
                                    field->heights_base = std::move(heights);
                                    restamp_terrain_field(*field);
                                    {
    terrain_dirty_tiles.insert(tile_key(field->grid_x, field->grid_y));
    mark_tile_dirty(field->grid_x, field->grid_y);
    refresh_terrain_gpu_from_memory(*field);
}
                                }
                            }
                        }
                    }
                }
        if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: loop_03_end");
