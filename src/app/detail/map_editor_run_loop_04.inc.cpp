            }
            if (!lmb) paint_drag_last_rail = -1;
            if (!lmb && lmb_was) {
                const float ddx = mx - static_cast<float>(lmb_down_x);
                const float ddy = my - static_cast<float>(lmb_down_y);
                editor_log::event("CLICK_UP",
                                  "dx=" + std::to_string(static_cast<int>(ddx)) + " dy=" +
                                      std::to_string(static_cast<int>(ddy)) + " | " + session_state());
                // Attach / parent pick: accept click even with small drag; keep mode until hit or Esc.
                const bool attach_pick = edit_mode == EditMode::AttachPickParent ||
                                         edit_mode == EditMode::AttachPickSpline;
                // Junction tab: Pick texture from the .sco / .sli under the click (before any other click use)
                const bool junc_tex_pick = junc.active && junc.tex_pick_kind != 0 && ddx * ddx + ddy * ddy < 36.f &&
                                           !imgui_overlay.wants_capture_mouse();
                if (junc_tex_pick) {
                    const float aspect_jt = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                    float wvp_jt[16]{};
                    camera.build_world_view_proj(aspect_jt, wvp_jt);
                    junc_tex_pick_click(mx, my, fw, fh, wvp_jt);
                } else if (attach_pick) {
                    const float aspect_sc = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                    float wvp_sc[16]{};
                    camera.build_world_view_proj(aspect_sc, wvp_sc);
                    // Prefer release position (more natural after aiming).
                    const float px = mx;
                    const float py = my;
                    if (edit_mode == EditMode::AttachPickParent) {
                        const int best = pick_object_index(px, py, fw, fh, wvp_sc);
                        int child_i = selected_object;
                        if (picking_varparent && varparent_pick_child_id != 0) {
                            child_i = -1;
                            for (std::size_t i = 0; i < edit_objects.size(); ++i) {
                                if (edit_objects[i].id == varparent_pick_child_id) {
                                    child_i = static_cast<int>(i);
                                    break;
                                }
                            }
                        }
                        if (best >= 0 && child_i >= 0 && best != child_i &&
                            static_cast<std::size_t>(child_i) < edit_objects.size()) {
                            auto& child = edit_objects[static_cast<std::size_t>(child_i)];
                            const auto& parent = edit_objects[static_cast<std::size_t>(best)];
                            if (picking_varparent) {
                                apply_varparent(child, parent.id);
                                persist_editor_xy(child.position.x, child.position.y);
                                selected_object = child_i;
                                show_object_at(static_cast<std::size_t>(child_i));
                                panel.set_status("varparent id=" + std::to_string(child.id) + " -> " +
                                                 std::to_string(parent.id));
                            } else {
                                edit_attachments.erase(
                                    std::remove_if(edit_attachments.begin(), edit_attachments.end(),
                                                   [&](const map::MapAttachObjectInst& a) {
                                                       return a.child_id == child.id;
                                                   }),
                                    edit_attachments.end());
                                map::MapAttachObjectInst a{};
                                a.sco_path = child.sco_path;
                                a.child_id = child.id;
                                a.parent_id = parent.id;
                                a.attach_point_index = panel.attach_point();
                                edit_attachments.push_back(a);
                                // (its meshes are there already: hung on again they would be two. Shiko215, PR 18)
                                if (object_has_alive_gpu(child.id)) attach_spawned.insert(child.id);
                                sync_object_gpu(child);
                                persist_editor_xy(child.position.x, child.position.y);
                                show_object_at(static_cast<std::size_t>(selected_object));
                                panel.set_status(omsi::ui::i18n::tr_lit("Attached ") + std::to_string(child.id) + " → " +
                                                 std::to_string(parent.id) + " [attachObj]");
                            }
                            picking_varparent = false;
                            varparent_pick_child_id = 0;
                            edit_mode = EditMode::None;
                        } else {
                            panel.set_status(picking_varparent
                                                 ? omsi::ui::i18n::tr_lit("Parent to: click otro objeto (Esc cancela)")
                                                 : omsi::ui::i18n::tr_lit("Attach obj: click el padre (Esc cancela)"));
                        }
                    } else { // AttachPickSpline
                        const int spl = pick_spline_index(px, py, fw, fh, wvp_sc);
                        if (spl < 0) {
                            panel.set_status(omsi::ui::i18n::tr_lit("Attach spline: click una spline visible (Esc cancela)"));
                        } else {
                            push_undo("attach_to_spline");
                            if (!bind_selected_object_to_spline(spl)) {
                                pop_undo("attach_bind_failed");
                                panel.set_status(
                                    omsi::ui::i18n::tr_lit("Attach spline: no se pudo bindear (¿mismo tile / índice?) — reintentá o Esc"));
                            } else {
                                refresh_editor_lists();
                                const auto& sref = edit_splines[static_cast<std::size_t>(spl)];
                                camera.ground_z = camera.target_z;
                                if (selected_object >= 0 &&
                                    static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                                    auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                                    if (const auto hit = camera.hit_ground_xy(px, py, fw, fh))
                                        apply_spline_attach_follow_xy(o, hit->x, hit->y);
                                    edit_mode = EditMode::Grab;
                                    grabbing = true;
                                    rotating = false;
                                    g_tap = 0;
                                    r_tap = 0;
                                    grab_suppress_g_cancel = true;
                                    attach_slide_armed = true;
                                    grab_start_x = o.position.x;
                                    grab_start_y = o.position.y;
                                    grab_start_z = o.position.z;
                                    grab_start_yaw = o.rotation_deg.x;
                                    grab_start_sa_offset_y = 0.f;
                                    if (const auto sa_it = spline_attach_obj_to_entry.find(o.id);
                                        sa_it != spline_attach_obj_to_entry.end() &&
                                        sa_it->second < edit_spline_attachments.size()) {
                                        grab_start_sa_offset_y =
                                            edit_spline_attachments[sa_it->second].att.offset_y;
                                    }
                                    panel.set_status(
                                        "Attach spline id=" + std::to_string(sref.id) +
                                        omsi::ui::i18n::tr_lit(" — mové sobre la .sli (along 0…") +
                                        std::to_string(static_cast<int>(sref.length + 0.5f)) +
                                        omsi::ui::i18n::tr_lit(" m) · LMB=asentar Esc=cancel (G no cancela)"));
                                } else {
                                    edit_mode = EditMode::None;
                                    grab_suppress_g_cancel = false;
                                    panel.set_status(omsi::ui::i18n::tr_lit("Attached to spline id=") + std::to_string(sref.id) +
                                                     " [splineAttachement]");
                                }
                            }
                        }
                    }
                } else if (marquee.phase == MarqueePhase::Select && marquee.dragging) {
                    editor_log::event(
                        "SHIFT_S_DRAG_END",
                        "dx=" + std::to_string(static_cast<int>(ddx)) + " dy=" +
                            std::to_string(static_cast<int>(ddy)) + " | " + session_state());
                    if (stream_removing()) {
                        clear_marquee_box();
                        marquee.dragging = false;
                        marquee.phase = MarqueePhase::None;
                        panel.set_status(omsi::ui::i18n::tr_lit("Marquee: cancelado (cambio de tile)"));
                    } else if (sel_shape == SelShapeMode::Circle) {
                        // Circle already painted frame-a-frame; keep mode armed until Pick simple.
                        clear_marquee_box();
                        marquee.dragging = false;
                        sel_lasso_pts.clear();
                        sel_circle_brush_upto = 0;
                        marquee.phase = MarqueePhase::Select;
                        marquee.intent = MarqueeIntent::SelectOnly;
                        panel.set_status(omsi::ui::i18n::tr_lit("Círculo: grupo ") + std::to_string(group_sel_obj.size()) + " obj / " +
                                         std::to_string(group_sel_spl.size()) +
                                         omsi::ui::i18n::tr_lit(" spl (seguí pintando o Pick simple)"));
                    } else {
                        const float aspect_m = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                        float wvp_m[16]{};
                        camera.build_world_view_proj(aspect_m, wvp_m);
                        finish_marquee_select(fw, fh, wvp_m);
                    }
                } else if (marquee.phase == MarqueePhase::Placing && ddx * ddx + ddy * ddy < 36.f) {
                    const int place_total =
                        static_cast<int>(marquee.track_obj.size() + marquee.track_spl.size());
                    int place_done = 0;
                    auto place_last_pump = std::chrono::steady_clock::now();
                    auto place_tick = [&](const char* kind) {
                        ++place_done;
                        auto& bst = panel.imgui_state();
                        bst.busy_overlay = true;
                        bst.busy_spinner = true;
                        bst.busy_title = omsi::ui::i18n::tr_lit("Colocando");
                        bst.busy_detail = std::string(kind) + " " + std::to_string(place_done) + "/" +
                                          std::to_string((std::max)(1, place_total));
                        bst.busy_progress =
                            place_total > 0 ? static_cast<float>(place_done) / static_cast<float>(place_total)
                                            : 1.f;
                        // (a whole frame is drawn for the progress: every 2 items, pasting 2000 drew ~1000 of them and froze
                        //  the editor 17 s in one frame; now at most every 100 ms)
                        const auto now = std::chrono::steady_clock::now();
                        if (now - place_last_pump >= std::chrono::milliseconds(100)) {
                            place_last_pump = now;
                            pump_editor_busy();
                        }
                    };
                    {
                        auto& bst = panel.imgui_state();
                        bst.busy_overlay = true;
                        bst.busy_spinner = true;
                        bst.busy_title = omsi::ui::i18n::tr_lit("Colocando");
                        bst.busy_detail = omsi::ui::i18n::tr_lit("escribiendo tiles");
                        bst.busy_progress = 0.f;
                        pump_editor_busy();
                    }
                    for (int idx : marquee.track_obj) {
                        if (idx >= 0 && static_cast<std::size_t>(idx) < edit_objects.size()) {
                            auto& o = edit_objects[static_cast<std::size_t>(idx)];
                            upsert_transient_object(o);
                            persist_editor_xy(o.position.x, o.position.y);
                            place_tick("objeto");
                        }
                    }
                    for (int idx : marquee.track_spl) {
                        if (idx >= 0 && static_cast<std::size_t>(idx) < edit_splines.size()) {
                            auto& s = edit_splines[static_cast<std::size_t>(idx)];
                            upsert_transient_spline(s);
                            if (auto* g = find_spline_gpu(s.id)) g->pinned = false;
                            persist_editor_xy(s.position.x, s.position.y);
                            place_tick("spline");
                        }
                    }
                    {
                        std::unordered_set<std::int32_t> placed_ids; // (one pass over the places, not one per object)
                        placed_ids.reserve(marquee.track_obj.size() * 2);
                        for (int idx : marquee.track_obj)
                            if (idx >= 0 && static_cast<std::size_t>(idx) < edit_objects.size())
                                placed_ids.insert(edit_objects[static_cast<std::size_t>(idx)].id);
                        if (!placed_ids.empty())
                            for (auto& sp : scene_places)
                                if (placed_ids.count(sp.object_id)) sp.pinned = false;
                    }
                    {
                        auto& bst = panel.imgui_state();
                        bst.busy_overlay = false;
                        bst.busy_spinner = false;
                        bst.busy_progress = -1.f;
                        bst.busy_title.clear();
                        bst.busy_detail.clear();
                    }
                    // Keep selection on the pasted/cloned items — only clear on empty-space click
                    // or when picking a different instance in the active tool section.
                    group_sel_obj = marquee.track_obj;
                    group_sel_spl = marquee.track_spl;
                    group_sel_obj_ids.clear();
                    group_sel_spl_ids.clear();
                    selected_object = -1;
                    selected_spline = -1;
                    for (int idx : group_sel_obj) {
                        if (idx >= 0 && static_cast<std::size_t>(idx) < edit_objects.size())
                            group_sel_obj_ids.push_back(edit_objects[static_cast<std::size_t>(idx)].id);
                    }
                    for (int idx : group_sel_spl) {
                        if (idx >= 0 && static_cast<std::size_t>(idx) < edit_splines.size())
                            group_sel_spl_ids.push_back(edit_splines[static_cast<std::size_t>(idx)].id);
                    }
                    if (group_sel_obj.size() == 1)
                        selected_object = group_sel_obj.front();
                    if (group_sel_spl.size() == 1)
                        selected_spline = group_sel_spl.front();
                    if (selected_object >= 0)
                        show_object_at(static_cast<std::size_t>(selected_object));
                    if (selected_spline >= 0)
                        show_spline_at(static_cast<std::size_t>(selected_spline));
                    marquee = {};
                    panel.set_status(omsi::ui::i18n::tr_lit("Colocado — selección conservada"));
                    log::info("editor marquee/paste placed (selection kept)");
                } else if ((marquee.phase == MarqueePhase::None || (marquee.phase == MarqueePhase::Select && !marquee.dragging)) && ddx * ddx + ddy * ddy < 36.f) {
                    const float aspect_sc =
                        (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                    float wvp_sc[16]{};
                    camera.build_world_view_proj(aspect_sc, wvp_sc);
                    if (edit_mode == EditMode::PickSplineGrad) {
                        const int mk = pick_spline_end_marker(static_cast<float>(lmb_down_x),
                                                              static_cast<float>(lmb_down_y), fw, fh, wvp_sc);
                        if (mk >= 0) {
                            const auto& marker = end_markers[static_cast<std::size_t>(mk)];
                            int sidx = -1;
                            for (std::size_t i = 0; i < edit_splines.size(); ++i) {
                                if (edit_splines[i].id == marker.owner_id) {
                                    sidx = static_cast<int>(i);
                                    break;
                                }
                            }
                            if (sidx >= 0) {
                                push_undo("spline_grad_edit_start");
                                selected_object = -1;
                                show_spline_at(static_cast<std::size_t>(selected_spline));
                                grad_edit_is_start = marker.is_start;
                                auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                                grad_edit_base = grad_edit_is_start ? s.start_grad : s.end_grad;
                                grab_height_my0 = static_cast<float>(lmb_down_y);
                                edit_mode = EditMode::EditSplineGrad;
                                panel.set_status(std::string(omsi::ui::i18n::tr_lit("Gradiente ")) +
                                                 (grad_edit_is_start ? omsi::ui::i18n::tr_lit("inicio") : omsi::ui::i18n::tr_lit("fin")) +
                                                 omsi::ui::i18n::tr_lit(": mové mouse (Y), LMB=confirma"));
                                log::info("editor edit gradient " +
                                          std::string(grad_edit_is_start ? "start" : "end") +
                                          " id=" + std::to_string(s.id));
                            } else {
                                panel.set_status(omsi::ui::i18n::tr_lit("G gradiente: flecha sin spline"));
                                edit_mode = EditMode::None;
                            }
                        } else {
                            panel.set_status(omsi::ui::i18n::tr_lit("G gradiente: click una flecha de extremo"));
                        }
                    } else if (edit_mode == EditMode::CompleteSpline && selected_spline >= 0 &&
                               static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                        const int mk = pick_spline_end_marker(static_cast<float>(lmb_down_x),
                                                              static_cast<float>(lmb_down_y), fw, fh, wvp_sc);
                        if (mk >= 0) {
                            float tx = 0.f, ty = 0.f, tz = 0.f, th = 0.f;
                            if (marker_pose(end_markers[static_cast<std::size_t>(mk)], tx, ty, tz, th)) {
                                auto& src = edit_splines[static_cast<std::size_t>(selected_spline)];
                                const auto end = spline::evaluate_spline(src, src.length);
                                const float dx = tx - end.x;
                                const float dy = ty - end.y;
                                const float dist = std::sqrt(dx * dx + dy * dy);
                                const float max_r = panel.spline_max_radius();
                                if (dist < 0.5f || dist > max_r) {
                                    panel.set_status(omsi::ui::i18n::tr_lit("Complete: distance ") + std::to_string(dist) +
                                                     omsi::ui::i18n::tr_lit(" outside max radius"));
                                } else {
                                    map::SplineInst ns = src;
                                    push_undo("complete_spline");
                                    ns.id = next_spline_id();
                                    ns.prev_id = src.id;
                                    ns.next_id = 0;
                                    ns.position.x = end.x;
                                    ns.position.y = end.y;
                                    ns.position.z = end.z;
                                    const float end_h_deg = end.heading_rad * (180.f / 3.14159265f);
                                    ns.heading_deg = end_h_deg;
                                    float out_len = 0.f, out_radius = 0.f;
                                    if (!spline::fit_spline_to_end_heading(end.x, end.y, end_h_deg, tx, ty, th,
                                                                           out_len, out_radius) ||
                                        out_len < 0.25f) {
                                        spline::fit_spline_to_xy(end.x, end.y, end_h_deg, tx, ty, out_len, out_radius);
                                    }
                                    ns.length = out_len;
                                    ns.radius = out_radius;
                                    src.next_id = ns.id;
                                    edit_splines.push_back(ns);
                                    remesh_spline(src);
                                    remesh_spline(edit_splines.back());
                                    upsert_transient_spline(src);
                                    upsert_transient_spline(edit_splines.back());
                                    persist_editor_xy(src.position.x, src.position.y);
                                    refresh_editor_lists();
                                    panel.set_status(omsi::ui::i18n::tr_lit("Complete → spline id=") + std::to_string(ns.id));
                                }
                            }
                        }
                        edit_mode = EditMode::None;
                    } else if (edit_mode == EditMode::Mesh) {
                        const float aspect_m = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                        float wvp_m[16]{};
                        camera.build_world_view_proj(aspect_m, wvp_m);
                        const bool ctrl_m = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                        const bool shift_m = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                        if (mesh_edit.uv_g) {
                            if (!mesh_edit.uv_canvas_hov && !mesh_edit.uv_win_focused &&
                                !imgui_overlay.wants_capture_mouse())
                                mesh_uv_g_end(false);
                        } else if (!imgui_overlay.wants_capture_mouse()) {
                            if (mesh_xform.active)
                                mesh_xform_confirm();
                            else if (mesh_trace.on)
                                mesh_trace_click(static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y), fw, fh, wvp_m);
                            else if (mesh_edit.tex_pick_kind != 0)
                                mesh_tex_pick_click(static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y), fw,
                                                    fh, wvp_m);
                            else if (mesh_edit.loopcut_on)
                                mesh_loopcut_apply();
                            else if (mesh_edit.knife_on)
                                mesh_knife_click(static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y), fw, fh);
                            else if (!mesh_edit.circle_sel) {
                                // Alt+click: loop select (Blender); Shift+Alt extends
                                const bool alt_m = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                                if (!(alt_m && mesh_loop_select_click(static_cast<float>(lmb_down_x),
                                                                      static_cast<float>(lmb_down_y), fw, fh, wvp_m,
                                                                      shift_m)))
                                    handle_mesh_click(static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y), fw,
                                                      fh, wvp_m, shift_m, ctrl_m);
                            }
                        }
                    } else if (sco_path_edit.active &&
                               (sco_path_edit.moving || sco_path_edit.rotating || sco_path_edit.following ||
                                sco_path_edit.placing) &&
                               (edit_mode == EditMode::Grab || edit_mode == EditMode::Rotate ||
                                edit_mode == EditMode::SplineFollow)) {
                        sco_path_commit_live();
                        sco_path_edit.moving = sco_path_edit.rotating = sco_path_edit.following =
                            sco_path_edit.placing = false;
                        editor_log::event("LMB_PLACE", "confirm sco path live | " + session_state());
                        edit_mode = EditMode::None;
                        grabbing = false;
                        rotating = false;
                        new_grab_lock_xy = false;
                        grab_suppress_g_cancel = false;
                        r_tap = 0;
                        g_tap = 0;
                    } else if (edit_mode != EditMode::None) {
                        if (edit_mode == EditMode::NewFollow || edit_mode == EditMode::NewGrab) {
                            // Bake grab translate into baked mesh origin before final remesh. Both modes move the
                            // mesh by an offset while placing (NewFollow too): left on after a NewFollow place, the
                            // remeshed spline was drawn that far again from its (right) origin
                            set_spline_chunk_offset(new_spline_draft.id, 0.f, 0.f);
                            push_undo("n_place_new_spline");
                            edit_splines.push_back(new_spline_draft);
                            transient_splines.push_back(new_spline_draft);
                            selected_spline = static_cast<int>(edit_splines.size() - 1);
                            selected_object = -1;
                            // Single selection on N place unless Shift keeps multi-select.
                            if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) == 0) {
                                group_sel_obj.clear();
                                group_sel_obj_ids.clear();
                                group_sel_spl.clear();
                                group_sel_spl_ids.clear();
                                group_sel_spl.push_back(selected_spline);
                                group_sel_spl_ids.push_back(edit_splines.back().id);
                            } else {
                                group_sel_spl.push_back(selected_spline);
                                group_sel_spl_ids.push_back(edit_splines.back().id);
                            }
                            remesh_spline(edit_splines.back());
                            clear_spline_wireframe(edit_splines.back());
                            const auto& s = edit_splines.back();
                            {
                                const auto mid = spline::evaluate_spline(s, s.length * 0.5f);
                                fire_place_asmr(editor::PlaceFxKind::SplineStripe, mid.x, mid.y, mid.z,
                                                (std::max)(1.f, s.length * 0.12f), 0, editor::SfxCue::WoodClick);
                            }
                            const auto a = spline::evaluate_spline(s, 0.f);
                            const auto b = spline::evaluate_spline(s, s.length);
                            place_marker(a.x, a.y, a.z + kArrowFloatZ, kArrowScale, false, s.id, true, false, 0, tile_gx,
                                         tile_gy, a.heading_rad);
                            place_marker(b.x, b.y, b.z + kArrowFloatZ, kArrowScale, false, s.id, false, false, 0, tile_gx,
                                         tile_gy, b.heading_rad);
                            if (const auto def = spline::load_sli(s.sli_path)) {
                                for (int pi = 0; pi < static_cast<int>(def->paths.size()); ++pi) {
                                    const auto& pp = def->paths[static_cast<std::size_t>(pi)];
                                    const auto p0 = spline::evaluate_spline(s, 0.f, pp.lateral, pp.height);
                                    const auto p1 =
                                        spline::evaluate_spline(s, s.length, pp.lateral, pp.height);
                                    place_marker(p0.x, p0.y, p0.z + kMarkFloatZ, 0.16f, true, s.id, true, false, pi, tile_gx,
                                                 tile_gy);
                                    place_marker(p1.x, p1.y, p1.z + kMarkFloatZ, 0.16f, true, s.id, false, false, pi,
                                                 tile_gx, tile_gy);
                                }
                            }
                            persist_editor_xy(s.position.x, s.position.y);
                            refresh_editor_lists();
                            if (show_path_rails) ensure_path_rails_for_owner(s.id, false);
                            show_spline_at(static_cast<std::size_t>(selected_spline));
                            SetFocus(glfwGetWin32Window(window));
                            log::info("editor placed NEW spline id=" + std::to_string(s.id));
                        } else if (edit_mode == EditMode::TrimSpline && selected_spline >= 0 &&
                                   static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                            pending_trim_split = true;
                            clear_trim_preview();
                            grabbing = false;
                            edit_mode = EditMode::None;
                            panel.set_status(omsi::ui::i18n::tr_lit("Split (Ctrl+R)…"));
                        } else if (edit_mode == EditMode::NewScoFollow) {
                            // Already spawned on N — commit pose to map_actual.
                            if (selected_object >= 0 &&
                                static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                                auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                                o.position = new_sco_draft.position;
                                o.rotation_deg = new_sco_draft.rotation_deg;
                                for (auto& t : transient_objects) {
                                    if (t.id == o.id) {
                                        t = o;
                                        break;
                                    }
                                }
                                sync_object_gpu(o);
                                persist_editor_xy(o.position.x, o.position.y);
                                refresh_editor_lists();
                                show_object_at(static_cast<std::size_t>(selected_object));
                                log::info("editor placed NEW sco id=" + std::to_string(o.id));
                                fire_place_asmr(editor::PlaceFxKind::PlaceBounce, o.position.x, o.position.y,
                                                o.position.z, object_place_radius(o.id), o.id,
                                                editor::SfxCue::StonePlace);
                                // A bus stop needs somewhere to wait: people only appear on the places of a "people
                                // standing" object close by. (o ends here: edit_objects grows)
                                if (const auto* stop_sco = sco::load_sco(o.sco_path); stop_sco && stop_sco->special == sco::ScoSpecial::Busstop) {
                                    const auto crowd = cfg.omsi_root / "Sceneryobjects" / "Generic" / "people_standing_small.sco";
                                    bool have = false;
                                    for (const auto& q : edit_objects)
                                        have |= std::hypot(q.position.x - o.position.x, q.position.y - o.position.y) < 25.f &&
                                                omsi::path_utf8(q.sco_path.filename()).rfind("people_standing", 0) == 0;
                                    std::error_code crowd_ec;
                                    if (!have && std::filesystem::exists(crowd, crowd_ec)) {
                                        const float h = o.rotation_deg.x * 0.017453292f;
                                        map::MapObjectInst w{};
                                        w.id = next_object_id();
                                        w.sco_path = crowd;
                                        w.position = o.position;
                                        w.position.x += std::cos(h) * 1.6f - std::sin(h) * 4.f;
                                        w.position.y += -std::sin(h) * 1.6f - std::cos(h) * 4.f;
                                        w.rotation_deg.x = o.rotation_deg.x;
                                        fill_sco_map_extras(w);
                                        edit_objects.push_back(w);
                                        spawn_editor_object_gpu(edit_objects.back());
                                        upsert_transient_object(edit_objects.back());
                                        persist_editor_xy(w.position.x, w.position.y);
                                        refresh_editor_lists();
                                        panel.set_status(omsi::ui::i18n::tr_lit("Parada puesta, con lugar para que espere la gente"));
                                    }
                                }
                            }
                        } else if (edit_mode == EditMode::EditSplineGrad && selected_spline >= 0 &&
                                   static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                            auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                            remesh_spline(s);
                            upsert_transient_spline(s);
                            persist_editor_xy(s.position.x, s.position.y);
                            show_spline_at(static_cast<std::size_t>(selected_spline));
                            panel.set_status(std::string(omsi::ui::i18n::tr_lit("Gradiente ")) +
                                             (grad_edit_is_start ? "inicio=" : "fin=") +
                                             std::to_string(grad_edit_is_start ? s.start_grad : s.end_grad) +
                                             "%");
                            log::info("editor gradient placed id=" + std::to_string(s.id));
                        } else if (edit_mode == EditMode::Grab && shift_s_move.active) {
                            const bool need_remesh = true;
                            std::vector<GroupSettleItem> items;
                            items.reserve(shift_s_move.items.size());
                            for (const auto& it : shift_s_move.items) {
                                GroupSettleItem g{};
                                g.kind = it.kind;
                                g.id = it.id;
                                items.push_back(g);
                            }
                            editor_log::event("SHIFT_S_MOVE_PLACE",
                                              "dx=" + std::to_string(shift_s_move.cur_dx) +
                                                  " dy=" + std::to_string(shift_s_move.cur_dy) +
                                                  " count=" + std::to_string(items.size()) +
                                                  " | " + session_state());
                            shift_s_move_clear();
                            const std::size_t placed_n = items.size();
                            if (!begin_group_settle(std::move(items), need_remesh)) {
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo: espera a que termine el guardado anterior"));
                            } else {
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo en cola async ") + std::to_string(placed_n) +
                                                 omsi::ui::i18n::tr_lit(" (se asienta en vivo, UI libre)"));
                            }
                            editor_log::event("LMB_PLACE", "confirm shift_s XY | " + session_state());
                            edit_mode = EditMode::None;
                            grabbing = false;
                            rotating = false;
                            new_grab_lock_xy = false;
                            r_tap = 0;
                            g_tap = 0;
                        } else if (edit_mode == EditMode::Grab && group_grab_active) {
                            const bool need_remesh = true;
                            std::vector<GroupSettleItem> items;
                            items.reserve(group_grab_index.size());
                            for (std::size_t i = 0; i < group_grab_index.size(); ++i) {
                                GroupSettleItem it{};
                                it.kind = group_grab_kind[i];
                                it.id = (i < group_grab_ids.size())
                                            ? group_grab_ids[i]
                                            : (group_grab_kind[i] == 0
                                                   ? edit_objects[static_cast<std::size_t>(group_grab_index[i])].id
                                                   : edit_splines[static_cast<std::size_t>(group_grab_index[i])].id);
                                items.push_back(it);
                            }
                            const std::size_t placed_n = items.size();
                            if (!begin_group_settle(std::move(items), need_remesh)) {
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo: espera a que termine el guardado anterior"));
                            } else {
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo en cola async ") + std::to_string(placed_n) +
                                                 omsi::ui::i18n::tr_lit(" (se asienta en vivo, UI libre)"));
                            }
                            editor_log::event("LMB_PLACE", "confirm group grab | " + session_state());
                            xform_soa.write_back(edit_objects);
                            edit_mode = EditMode::None;
                            grabbing = false;
                            rotating = false;
                            new_grab_lock_xy = false;
                            r_tap = 0;
                            g_tap = 0;
                        } else if (edit_mode == EditMode::Rotate) {
                            const bool snap90 = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                            auto snap_yaw = [&](float free_deg) {
                                if (!snap90) return free_deg;
                                float rel = free_deg - grab_start_yaw;
                                while (rel > 180.f) rel -= 360.f;
                                while (rel < -180.f) rel += 360.f;
                                return grab_start_yaw + std::round(rel / 90.f) * 90.f;
                            };
                            auto apply_yaw_at = [&](float wx, float wy) {
                                if (selected_spline >= 0 &&
                                    static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                                    auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                                    const float dx = wx - s.position.x;
                                    const float dy = wy - s.position.y;
                                    if (dx * dx + dy * dy > 1.e-4f) {
                                        s.heading_deg =
                                            snap_yaw(std::atan2(dx, dy) * (180.f / 3.14159265f));
                                        remesh_spline(s);
                                        persist_editor_xy(s.position.x, s.position.y);
                                        show_spline_at(static_cast<std::size_t>(selected_spline));
                                    }
                                } else if (selected_object >= 0 &&
                                           static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                                    auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                                    const float dx = wx - o.position.x;
                                    const float dy = wy - o.position.y;
                                    if (dx * dx + dy * dy > 1.e-4f) {
                                        turn_object_yaw(o, snap_yaw(std::atan2(dx, dy) * (180.f / 3.14159265f)));
                                        sync_object_gpu(o);
                                        persist_editor_xy(o.position.x, o.position.y);
                                        show_object_at(static_cast<std::size_t>(selected_object));
                                    }
                                }
                            };
                            bool deselect_group = false;
                            if (!group_rotate_active && (!group_sel_obj.empty() || !group_sel_spl.empty())) {
                                if (ddx * ddx + ddy * ddy < 36.f) {
                                    const float aspect_d =
                                        (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                                    float wvp_d[16]{};
                                    camera.build_world_view_proj(aspect_d, wvp_d);
                                    const int spl_d = pick_spline_index(static_cast<float>(lmb_down_x),
                                                                        static_cast<float>(lmb_down_y), fw, fh, wvp_d);
                                    const int obj_d = pick_object_index(static_cast<float>(lmb_down_x),
                                                                        static_cast<float>(lmb_down_y), fw, fh, wvp_d);
                                    if (spl_d < 0 && obj_d < 0) deselect_group = true;
                                }
                            }
                            if (deselect_group) {
                                group_sel_obj.clear();
                                group_sel_spl.clear();
                                group_sel_obj_ids.clear();
                                group_sel_spl_ids.clear();
                                selected_spline = -1;
                                selected_object = -1;
                                panel.set_selection_text("(none)");
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo deseleccionado"));
                                editor_log::event("SHIFT_S_CLEAR", session_state());
                                shift_s_move_clear();
                                group_rotate_active = false;
                                group_rot_have_ref = false;
                                group_grab_active = false;
                                group_grab_kind.clear();
                                group_grab_index.clear();
                                group_grab_ids.clear();
                                group_off_x.clear();
                                group_off_y.clear();
                                group_off_z.clear();
                                group_grab_start_z.clear();
                                group_grab_mesh_ox.clear();
                                group_grab_mesh_oy.clear();
                                group_start_yaw.clear();
                                edit_mode = EditMode::None;
                                grabbing = false;
                                rotating = false;
                                new_grab_lock_xy = false;
                                r_tap = 0;
                                g_tap = 0;
                            } else if (group_rotate_active && !group_grab_index.empty()) {
                                (void)confirm_group_rotate_place("lmb_rotate");
                            } else {
                                if (!group_rotate_active) {
                                    camera.ground_z = camera.target_z;
                                    if (const auto hit = camera.hit_ground_xy(static_cast<float>(lmb_down_x),
                                                                              static_cast<float>(lmb_down_y), fw, fh))
                                        apply_yaw_at(hit->x, hit->y);
                                }
                                edit_mode = EditMode::None;
                                grabbing = false;
                                rotating = false;
                                group_rotate_active = false;
                                group_rot_have_ref = false;
                                new_grab_lock_xy = false;
                                r_tap = 0;
                                g_tap = 0;
                                panel.set_status(snap90 ? omsi::ui::i18n::tr_lit("Rotacion 90 confirmada (LMB)")
                                                          : omsi::ui::i18n::tr_lit("Rotacion confirmada (LMB)"));
                                if (selected_object >= 0 &&
                                    static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                                    const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                                    if (show_path_rails) rebuild_path_rails_for_owner(o.id, true);
                                    fire_place_asmr(editor::PlaceFxKind::RotateChips, o.position.x, o.position.y,
                                                    o.position.z, object_place_radius(o.id), o.id,
                                                    editor::SfxCue::GravelScrape);
                                } else if (selected_spline >= 0 &&
                                           static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                                    const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                                    if (show_path_rails) rebuild_path_rails_for_owner(s.id, false);
                                    fire_place_asmr(editor::PlaceFxKind::RotateChips, s.position.x, s.position.y,
                                                    s.position.z, (std::max)(1.f, s.length * 0.08f), 0,
                                                    editor::SfxCue::GravelScrape);
                                }
                            }
                        } else if (edit_mode == EditMode::GrabHeight) {
                            bool deselect_group = false;
                            if (!shift_s_move.active && !group_grab_active && !group_rotate_active &&
                                (!group_sel_obj.empty() || !group_sel_spl.empty())) {
                                if (ddx * ddx + ddy * ddy < 36.f) {
                                    const float aspect_d =
                                        (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                                    float wvp_d[16]{};
                                    camera.build_world_view_proj(aspect_d, wvp_d);
                                    const int spl_d = pick_spline_index(static_cast<float>(lmb_down_x),
                                                                        static_cast<float>(lmb_down_y), fw, fh, wvp_d);
                                    const int obj_d = pick_object_index(static_cast<float>(lmb_down_x),
                                                                        static_cast<float>(lmb_down_y), fw, fh, wvp_d);
                                    if (spl_d < 0 && obj_d < 0) deselect_group = true;
                                }
                            }
                            if (deselect_group) {
                                group_sel_obj.clear();
                                group_sel_spl.clear();
                                group_sel_obj_ids.clear();
                                group_sel_spl_ids.clear();
                                selected_spline = -1;
                                selected_object = -1;
                                panel.set_selection_text("(none)");
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo deseleccionado"));
                                editor_log::event("SHIFT_S_CLEAR", session_state());
                                shift_s_move_clear();
                                group_rotate_active = false;
                                group_rot_have_ref = false;
                                group_grab_active = false;
                                group_grab_kind.clear();
                                group_grab_index.clear();
                                group_grab_ids.clear();
                                group_off_x.clear();
                                group_off_y.clear();
                                group_off_z.clear();
                                group_grab_start_z.clear();
                                group_grab_mesh_ox.clear();
                                group_grab_mesh_oy.clear();
                                group_start_yaw.clear();
                                edit_mode = EditMode::None;
                                grabbing = false;
                                rotating = false;
                                new_grab_lock_xy = false;
                                r_tap = 0;
                                g_tap = 0;
                            } else {
                                const bool need_remesh = true;
                                if (shift_s_move.active) {
                                    std::vector<GroupSettleItem> items;
                                    items.reserve(shift_s_move.items.size());
                                    for (const auto& it : shift_s_move.items) {
                                        GroupSettleItem g{};
                                        g.kind = it.kind;
                                        g.id = it.id;
                                        items.push_back(g);
                                    }
                                    shift_s_move_clear();
                                    if (!begin_group_settle(std::move(items), need_remesh))
                                        panel.set_status(omsi::ui::i18n::tr_lit("Grupo: espera a que termine el guardado anterior"));
                                    else
                                        panel.set_status(omsi::ui::i18n::tr_lit("Altura confirmada (Shift+S grupo)"));
                                } else if (group_grab_active) {
                                    std::vector<GroupSettleItem> items;
                                    items.reserve(group_grab_index.size());
                                    for (std::size_t i = 0; i < group_grab_index.size(); ++i) {
                                        GroupSettleItem it{};
                                        it.kind = group_grab_kind[i];
                                        it.id = (i < group_grab_ids.size())
                                                    ? group_grab_ids[i]
                                                    : (group_grab_kind[i] == 0
                                                           ? edit_objects[static_cast<std::size_t>(
                                                                 group_grab_index[i])]
                                                                 .id
                                                           : edit_splines[static_cast<std::size_t>(
                                                                 group_grab_index[i])]
                                                                 .id);
                                        items.push_back(it);
                                    }
                                    if (!begin_group_settle(std::move(items), need_remesh))
                                        panel.set_status(omsi::ui::i18n::tr_lit("Grupo: espera a que termine el guardado anterior"));
                                    else
                                        panel.set_status(omsi::ui::i18n::tr_lit("Altura confirmada (grupo)"));
                                } else if (selected_object >= 0 &&
                                           static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                                    sync_object_gpu(edit_objects[static_cast<std::size_t>(selected_object)]);
                                    persist_editor_xy(
                                        edit_objects[static_cast<std::size_t>(selected_object)].position.x,
                                        edit_objects[static_cast<std::size_t>(selected_object)].position.y);
                                    show_object_at(static_cast<std::size_t>(selected_object));
                                    panel.set_status(omsi::ui::i18n::tr_lit("Altura confirmada (LMB)"));
                                } else if (selected_spline >= 0 &&
                                           static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                                    auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                                    remesh_spline(s);
                                    set_spline_chunk_offset(s.id, 0.f, 0.f, 0.f);
                                    rebuild_path_rails_for_owner(s.id, false);
                                    sync_all_end_markers();
                                    grab_mesh_ox = s.position.x;
                                    grab_mesh_oy = s.position.y;
                                    grab_mesh_oz = s.position.z;
                                    persist_editor_xy(s.position.x, s.position.y);
                                    show_spline_at(static_cast<std::size_t>(selected_spline));
                                    panel.set_status(omsi::ui::i18n::tr_lit("Altura confirmada (LMB)"));
                                }
                                editor_log::event("LMB_PLACE", "confirm grab height | " + session_state());
                                edit_mode = EditMode::None;
                                grabbing = false;
                                rotating = false;
                                new_grab_lock_xy = false;
                                r_tap = 0;
                                g_tap = 0;
                            }
                        } else if (shift_s_move.active || group_grab_active || group_rotate_active) {
                            // Fallback settle (should not reach for GrabHeight/Rotate).
                            const bool from_shift_s = shift_s_move.active;
                            const bool need_remesh = true;
                            std::vector<GroupSettleItem> items;
                            if (from_shift_s) {
                                items.reserve(shift_s_move.items.size());
                                for (const auto& it : shift_s_move.items) {
                                    GroupSettleItem g{};
                                    g.kind = it.kind;
                                    g.id = it.id;
                                    items.push_back(g);
                                }
                                shift_s_move_clear();
                            } else {
                                items.reserve(group_grab_index.size());
                                for (std::size_t i = 0; i < group_grab_index.size(); ++i) {
                                    GroupSettleItem it{};
                                    it.kind = group_grab_kind[i];
                                    it.id = (i < group_grab_ids.size())
                                                ? group_grab_ids[i]
                                                : (group_grab_kind[i] == 0
                                                       ? edit_objects[static_cast<std::size_t>(
                                                             group_grab_index[i])]
                                                             .id
                                                       : edit_splines[static_cast<std::size_t>(
                                                             group_grab_index[i])]
                                                             .id);
                                    items.push_back(it);
                                }
                            }
                            const std::size_t placed_n = items.size();
                            if (!begin_group_settle(std::move(items), need_remesh)) {
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo: espera a que termine el guardado anterior"));
                            } else {
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo en cola async ") + std::to_string(placed_n) +
                                                 omsi::ui::i18n::tr_lit(" (se asienta en vivo, UI libre)"));
                            }
                        } else if (selected_object >= 0 &&
                                   static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                            sync_object_gpu(edit_objects[static_cast<std::size_t>(selected_object)]);
                            persist_editor_xy(edit_objects[static_cast<std::size_t>(selected_object)].position.x,
                                              edit_objects[static_cast<std::size_t>(selected_object)].position.y);
                            show_object_at(static_cast<std::size_t>(selected_object));
                            log::info("editor place object id=" +
                                      std::to_string(edit_objects[static_cast<std::size_t>(selected_object)].id));
                        } else if (selected_spline < 0 && chain_sel_handle_spline != 0 &&
                                   (spline_grab_target != 0 || !fill_temp_ids.empty() ||
                                    !node_starter_ids.empty())) {
                            // Fallback PLACE: se perdió selected_spline (click en bola) pero hay
                            // estado de nodo/fill — resolver primary y remesh sólido.
                            for (int i = 0; i < static_cast<int>(edit_splines.size()); ++i) {
                                if (edit_splines[static_cast<std::size_t>(i)].id ==
                                    chain_sel_handle_spline) {
                                    selected_spline = i;
                                    break;
                                }
                            }
                            if (selected_spline < 0 && !node_starter_ids.empty()) {
                                for (int i = 0; i < static_cast<int>(edit_splines.size()); ++i) {
                                    if (edit_splines[static_cast<std::size_t>(i)].id ==
                                        node_starter_ids[0]) {
                                        selected_spline = i;
                                        break;
                                    }
                                }
                            }
                            log::info("[chain_dbg] PLACE fallback resolve selected_spline=" +
                                      std::to_string(selected_spline) + " chain_sel=" +
                                      std::to_string(chain_sel_handle_spline));
                        }
                        if (selected_spline >= 0 &&
                            static_cast<std::size_t>(selected_spline) < edit_splines.size() &&
                            (edit_mode == EditMode::Grab || edit_mode == EditMode::GrabHeight ||
                             edit_mode == EditMode::SplineFollow ||
                             grabbing || !fill_temp_ids.empty() || !node_starter_ids.empty())) {
                            auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                            // laid on the road below by this G (Alt / "Alinear a la spline de abajo"): its parts
                            // are worked out next frame (spline_sets_tick), no end-in-mesh on top of that
                            const bool conformed = edit_mode == EditMode::Grab && conform_drag.sid == s.id;
                            if (conformed) conform_commit_pending = s.id;
                            else if (edit_mode != EditMode::GrabHeight) end_in_mesh_apply(s);
                            log::info("[chain_dbg] PLACE begin id=" + std::to_string(s.id) +
                                      " prev=" + std::to_string(s.prev_id) +
                                      " next=" + std::to_string(s.next_id) +
                                      " temps=" + std::to_string(fill_temp_ids.size()) +
                                      " starters=" + std::to_string(node_starter_ids.size()) +
                                      " enders=" + std::to_string(node_ender_ids.size()));
                            dump_fill_chain("PLACE-before", s.prev_id != 0 ? s.prev_id : s.id, s.id);
                            if (s.next_id != 0)
                                dump_fill_chain("PLACE-after", s.id, s.next_id);
                            // Remesh sólido de todo lo tocado (cadena + nodo multi + temps + RR grupo)
                            {
                                std::unordered_set<std::int32_t> place_ids;
                                place_ids.insert(s.id);
                                for (int gsi : group_sel_spl) {
                                    if (gsi >= 0 && static_cast<std::size_t>(gsi) < edit_splines.size())
                                        place_ids.insert(edit_splines[static_cast<std::size_t>(gsi)].id);
                                }
                                for (std::int32_t tid : fill_temp_ids) place_ids.insert(tid);
                                for (std::int32_t id : node_starter_ids) place_ids.insert(id);
                                for (std::int32_t id : node_ender_ids) place_ids.insert(id);
                                std::int32_t root = s.id;
                                for (int i = 0; i < 32; ++i) {
                                    auto* sp = find_spline_by_id(root);
                                    if (!sp || sp->prev_id == 0) break;
                                    root = sp->prev_id;
                                }
                                for (int hop = 0; hop < 64 && root != 0; ++hop) {
                                    place_ids.insert(root);
                                    auto* sp = find_spline_by_id(root);
                                    if (!sp) break;
                                    root = sp->next_id;
                                }
                                for (std::int32_t sid : node_starter_ids) {
                                    std::int32_t id = sid;
                                    for (int hop = 0; hop < 32 && id != 0; ++hop) {
                                        place_ids.insert(id);
                                        auto* sp = find_spline_by_id(id);
                                        if (!sp) break;
                                        id = sp->next_id;
                                    }
                                }
                                for (std::int32_t id : place_ids) {
                                    auto* sp = find_spline_by_id(id);
                                    if (!sp) continue;
                                    set_spline_chunk_offset(sp->id, 0.f, 0.f, 0.f);
                                    remesh_spline_one(*sp, false, false);
                                    clear_spline_wireframe(*sp);
                                    rebuild_path_rails_for_owner(sp->id, false);
                                    if (auto* gpu = find_spline_gpu(sp->id)) {
                                        for (auto c : gpu->chunks) {
                                            renderer.set_chunk_wireframe(c, false);
                                            renderer.set_chunk_visible(c, true);
                                        }
                                    } else {
                                        // GPU entry missing after N/RR: sync remesh once to create strips.
                                        remesh_spline_one(*sp, false, true);
                                        clear_spline_wireframe(*sp);
                                    }
                                    const auto e = spline::evaluate_spline(*sp, sp->length);
                                    log::info("[chain_dbg] PLACE remesh id=" + std::to_string(sp->id) +
                                              " start=(" + std::to_string(sp->position.x) + "," +
                                              std::to_string(sp->position.y) + ") h=" +
                                              std::to_string(sp->heading_deg) +
                                              " L=" + std::to_string(sp->length) +
                                              " R=" + std::to_string(sp->radius) +
                                              " end=(" + std::to_string(e.x) + "," +
                                              std::to_string(e.y) + ") next=" +
                                              std::to_string(sp->next_id));
                                }
                            }
                            set_spline_chunk_offset(s.id, 0.f, 0.f, 0.f);
                            sync_all_end_markers();
                            grab_mesh_ox = s.position.x;
                            grab_mesh_oy = s.position.y;
                            grab_mesh_oz = s.position.z;
                            spline_grab_target = 0;
                            node_height_mode = false;
                            grab_spline_id = 0;
                            node_grab_snap_valid = false;
                            // Bridges del fill/nodo quedan permanentes (ya no son "temps")
                            fill_temp_ids.clear();
                            if (!fill_temp_pool.empty()) {
                                for (std::int32_t tid : fill_temp_pool) {
                                    if (auto* gpu = find_spline_gpu(tid)) {
                                        for (auto c : gpu->chunks) {
                                            renderer.set_chunk_visible(c, false);
                                            renderer.set_chunk_wireframe(c, false);
                                        }
                                    }
                                }
                                purge_unused_fill_temps();
                            }
                            fill_temp_pool.clear();
                            node_starter_ids.clear();
                            node_starter_fex.clear();
                            node_starter_fey.clear();
                            node_starter_feh.clear();
                            node_ender_ids.clear();
                            chain_fix_next_id = 0;
                            chain_fix_prev_id = 0;
                            chain_fix_next_valid = false;
                            persist_editor_xy(s.position.x, s.position.y);
                            show_spline_at(static_cast<std::size_t>(selected_spline));
                            log::info("editor place spline id=" + std::to_string(s.id));
                        }
                        if (edit_mode != EditMode::GrabHeight && edit_mode != EditMode::Rotate) {
                            // attach_slide_armed only belongs to the Attach->Grab slide. When it stayed set (it was never
                            // cleared on N / Esc), every placement click was swallowed here: nothing got placed, the
                            // mode never ended and the next click pushed the same draft again (duplicates).
                            if (attach_slide_armed && edit_mode != EditMode::Grab) attach_slide_armed = false;
                            if (attach_slide_armed) {
                                attach_slide_armed = false; // first click only arms the slide; the next one places
                                panel.set_status(
                                    omsi::ui::i18n::tr_lit("Attach spline: deslizá sobre la .sli · LMB=asentar Esc=cancel"));
                            } else {
                            editor_log::event("LMB_PLACE", "confirm edit_mode was active | " + session_state());
                            if (selected_object >= 0 &&
                                static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                                const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                                fire_place_asmr(editor::PlaceFxKind::SoftPuff, o.position.x, o.position.y,
                                                o.position.z, object_place_radius(o.id), 0,
                                                editor::SfxCue::WoodThud);
                            } else if (selected_spline >= 0 &&
                                       static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                                const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                                fire_place_asmr(editor::PlaceFxKind::SplineStripe, s.position.x, s.position.y,
                                                s.position.z, (std::max)(1.f, s.length * 0.08f), 0,
                                                editor::SfxCue::GravelScrape);
                            }
                            sco_path_edit.moving = sco_path_edit.rotating = sco_path_edit.following =
                                sco_path_edit.placing = false;
                            edit_mode = EditMode::None;
                            grabbing = false;
                            rotating = false;
                            new_grab_lock_xy = false;
                            grab_suppress_g_cancel = false;
                            attach_slide_armed = false;
                            r_tap = 0;
                            g_tap = 0;
                            }
                        }
                    } else {
                        const float aspect =
                            (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                        float wvp_pick[16]{};
                        camera.build_world_view_proj(aspect, wvp_pick);
                        const bool ctrl_held = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                        const bool shift_held = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                        if (edit_mode == EditMode::Mesh) {
                            if (mesh_edit.uv_g) {
                                if (!mesh_edit.uv_canvas_hov && !mesh_edit.uv_win_focused &&
                                    !imgui_overlay.wants_capture_mouse())
                                    mesh_uv_g_end(false);
                            } else if (!imgui_overlay.wants_capture_mouse()) {
                                if (mesh_xform.active)
                                    mesh_xform_confirm();
                                else if (mesh_trace.on)
                                    mesh_trace_click(static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y), fw, fh, wvp_pick);
                                else if (mesh_edit.tex_pick_kind != 0)
                                    mesh_tex_pick_click(static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y),
                                                        fw, fh, wvp_pick);
                                else if (mesh_edit.loopcut_on)
                                    mesh_loopcut_apply();
                                else if (mesh_edit.knife_on)
                                    mesh_knife_click(static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y), fw,
                                                     fh);
                                else if (!mesh_edit.circle_sel) {
                                    const bool alt_m = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                                    if (!(alt_m && mesh_loop_select_click(static_cast<float>(lmb_down_x),
                                                                          static_cast<float>(lmb_down_y), fw, fh,
                                                                          wvp_pick, shift_held)))
                                        handle_mesh_click(static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y),
                                                          fw, fh, wvp_pick, shift_held, ctrl_held);
                                }
                            }
                        } else {
                        bool sco_path_click = false;
                        if (sco_path_edit.active && edit_mode == EditMode::None) {
                            // Native .sco path editor: the clickable visual is the rail.
                            const int rail = pick_path_rail(static_cast<float>(lmb_down_x),
                                                            static_cast<float>(lmb_down_y), fw, fh, wvp_pick,
                                                            true);
                            if (rail >= 0) {
                                const auto& pr = path_rails[static_cast<std::size_t>(rail)];
                                if (pr.from_object && pr.owner_id == sco_path_edit.object_id) {
                                    const int path_idx = pr.path_index;
                                    selected_spline = -1;
                                    selected_object = -1;
                                    selected_path_rail = rail;
                                    if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0)
                                        sco_path_edit.toggle_select(path_idx);
                                    else
                                        sco_path_edit.select_only(path_idx);
                                    panel.hide_path_rule();
                                    panel.set_status("Path .sco " + std::to_string(path_idx) + " (id " +
                                                     std::to_string(path_idx) + ")");
                                    sco_path_click = true;
                                }
                            }
                        }
                        if (!sco_path_click) {
                            // Tracks & Trips (Add Station / Show Timetable) and Station Links (start / end):
                            // only [busstop] objects are valid targets, picked in the 3D view.
                            extern int g_omsi_tt_mode;
                            extern int g_omsi_sl_mode;
                            const bool stop_pick =
                                edit_mode == EditMode::None &&
                                ((ev.tool == ui::EditorTool::TracksTrips && g_omsi_tt_mode >= 1) ||
                                 (ev.tool == ui::EditorTool::StationLinks && g_omsi_sl_mode <= 1));
                            if (stop_pick) {
                                const int bi2 = pick_object_index(static_cast<float>(lmb_down_x),
                                                                  static_cast<float>(lmb_down_y), fw, fh, wvp_pick);
                                if (bi2 >= 0 && static_cast<std::size_t>(bi2) < edit_objects.size()) {
                                    const auto& bo = edit_objects[static_cast<std::size_t>(bi2)];
                                    const auto bm = sco::load_sco(bo.sco_path);
                                    if (bm && bm->special == sco::ScoSpecial::Busstop) {
                                        auto& man = omsi::tt::global_tt_man();
                                        man.ensure_loaded(cfg.global.root);
                                        selected_object = bi2;
                                        selected_spline = -1;
                                        const auto oid = bo.id;
                                        if (ev.tool == ui::EditorTool::TracksTrips && g_omsi_tt_mode == 1) {
                                            std::string bname;
                                            std::int32_t tile_i = 0;
                                            const int bidx = man.find_busstop_by_object(oid);
                                            if (bidx >= 0) {
                                                bname = man.data.busstops[static_cast<std::size_t>(bidx)].name;
                                                tile_i = man.data.busstops[static_cast<std::size_t>(bidx)].tile_index;
                                            }
                                            if (man.selected_trip < 0) {
                                                panel.set_status(omsi::ui::i18n::tr_lit("TT Add Station: crea/selecciona un trip"));
                                            } else if (man.add_trip_busstop(man.selected_trip, oid, bname, tile_i,
                                                                            man.selected_track_entry,
                                                                            man.selected_trip_station + 1)) {
                                                panel.set_status("TT +station id=" + std::to_string(oid) +
                                                                 (bname.empty() ? "" : " " + bname));
                                            } else {
                                                panel.set_status(omsi::ui::i18n::tr_lit("TT Add Station: elegí antes la track entry de esta parada"));
                                            }
                                        } else if (ev.tool == ui::EditorTool::TracksTrips && g_omsi_tt_mode == 2) {
                                            omsi::tt::ui::global_ui().show_station_timetable(man, oid);
                                            panel.set_status(omsi::ui::i18n::tr_lit("Timetable of station ") + std::to_string(oid));
                                        } else if (ev.tool == ui::EditorTool::StationLinks) {
                                            if (man.selected_stnlink < 0) man.add_stnlink();
                                            man.set_stnlink_busstop(man.selected_stnlink, oid, g_omsi_sl_mode == 0);
                                            panel.set_status(std::string("SL Set ") + (g_omsi_sl_mode == 0 ? omsi::ui::i18n::tr_lit("Start") : omsi::ui::i18n::tr_lit("End")) +
                                                             " id=" + std::to_string(oid));
                                        }
                                        sco_path_click = true;
                                    }
                                }
                            }
                        }
                        if (!sco_path_click) {
                            extern int g_omsi_tt_mode;
                            extern int g_omsi_sl_mode;
                            if (edit_mode == EditMode::None &&
                                (g_omsi_tt_mode == 0 ||
                                 (g_omsi_sl_mode == 2 && panel.current_tool() == ui::EditorTool::StationLinks))) {
                                const int rail_tt = pick_path_rail(static_cast<float>(lmb_down_x),
                                                                   static_cast<float>(lmb_down_y), fw, fh, wvp_pick,
                                                                   true);
                                if (rail_tt >= 0) {
                                    const auto& pr = path_rails[static_cast<std::size_t>(rail_tt)];
                                    auto resolve_tile = [&]() -> std::int32_t {
                                        int ti = 0;
                                        for (const auto& ref : cfg.global.tiles) {
                                            if (ref.grid_x == pr.tile_gx && ref.grid_y == pr.tile_gy) return ti;
                                            ++ti;
                                        }
                                        return 0;
                                    };
                                    // Builds the PathPickInfo of one rail (same data OMSI's RefreshTrackEntry caches).
                                    auto build_tt_pick = [&](const PathRail& rr) {
                                        omsi::tt::PathPickInfo pick{};
                                        pick.owner_id = rr.owner_id;
                                        pick.path_index = rr.path_index;
                                        int ti2 = 0, tile_found = 0;
                                        for (const auto& ref : cfg.global.tiles) {
                                            if (ref.grid_x == rr.tile_gx && ref.grid_y == rr.tile_gy) { tile_found = ti2; break; }
                                            ++ti2;
                                        }
                                        pick.tile_index = tile_found;
                                        pick.internal_path_no = rr.path_index;
                                        pick.length = 0.f;
                                        if (!rr.from_object) {
                                            for (const auto& sp2 : edit_splines)
                                                if (sp2.id == rr.owner_id) { pick.length = sp2.length > 0.f ? sp2.length : 0.f; break; }
                                        } else {
                                            // Real .sco path length (arcs given in degrees are converted with the radius).
                                            for (const auto& o : edit_objects) {
                                                if (o.id != rr.owner_id) continue;
                                                if (const auto sco_m = sco::load_sco(o.sco_path)) {
                                                    if (rr.path_index >= 0 &&
                                                        static_cast<std::size_t>(rr.path_index) < sco_m->paths.size()) {
                                                        const auto& pth = sco_m->paths[static_cast<std::size_t>(rr.path_index)];
                                                        float plen = std::abs(pth.length);
                                                        if (std::abs(pth.radius) > 0.001f && plen > 0.001f && plen <= 360.f &&
                                                            plen / std::abs(pth.radius) > 3.2f)
                                                            plen = std::abs(pth.radius) * plen * (3.14159265f / 180.f);
                                                        pick.length = plen;
                                                    }
                                                }
                                                break;
                                            }
                                        }
                                        return pick;
                                    };
                                    if (g_omsi_tt_mode == 0 && panel.current_tool() == ui::EditorTool::TracksTrips) {
                                        auto& man = omsi::tt::global_tt_man();
                                        man.ensure_loaded(cfg.global.root);
                                        // The selection comes from the ImGui combos only (no legacy file list).
                                        if (man.selected_track < 0 && !man.data.tracks.empty()) man.selected_track = 0;
                                        // Ctrl: complete the route from the last picked rail to this one (same
                                        // endpoint-chain search as the Traffic tab), in path order.
                                        std::vector<int> to_add;
                                        const bool ctrl_now = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                                        if (ctrl_now && traffic_anchor_rail >= 0 && !traffic_chain_rails.empty()) {
                                            for (const int cr : traffic_chain_rails)
                                                if (cr != traffic_anchor_rail && cr >= 0 &&
                                                    static_cast<std::size_t>(cr) < path_rails.size())
                                                    to_add.push_back(cr);
                                        }
                                        if (std::find(to_add.begin(), to_add.end(), rail_tt) == to_add.end())
                                            to_add.push_back(rail_tt);
                                        int added = 0;
                                        for (const int ri : to_add) {
                                            const auto& rr = path_rails[static_cast<std::size_t>(ri)];
                                            if (man.add_track_entry(man.selected_track, man.selected_track_entry,
                                                                    build_tt_pick(rr)))
                                                ++added;
                                        }
                                        if (added > 0) {
                                            traffic_anchor_rail = rail_tt;
                                            traffic_chain_rails.clear();
                                            panel.set_status("TT +" + std::to_string(added) + " track entr" +
                                                             (added == 1 ? "y" : "ies") + omsi::ui::i18n::tr_lit(" (Ctrl = completar ruta)"));
                                            sco_path_click = true;
                                        } else {
                                            panel.set_status(omsi::ui::i18n::tr_lit("TT Add Trackentry: crea/selecciona un track"));
                                        }
                                    }
                                    if (g_omsi_sl_mode == 2 && panel.current_tool() == ui::EditorTool::StationLinks &&
                                        !omsi::tt::global_tt_man().ensure_loaded(cfg.global.root)) {
                                        panel.set_status(omsi::ui::i18n::tr_lit("Leyendo los horarios del mapa..."));
                                    } else if (g_omsi_sl_mode == 2 && panel.current_tool() == ui::EditorTool::StationLinks) {
                                        auto& man = omsi::tt::global_tt_man();
                                        if (man.selected_stnlink < 0) man.add_stnlink();
                                        omsi::tt::PathPickInfo pick{};
                                        pick.owner_id = pr.owner_id;
                                        pick.path_index = pr.path_index;
                                        pick.tile_index = resolve_tile();
                                        pick.length = 0.f;
                                        if (man.add_stnlink_entry(man.selected_stnlink, man.selected_stnlink_entry, pick)) {
                                            panel.set_status("SL +segment id=" + std::to_string(pick.owner_id) +
                                                             omsi::ui::i18n::tr_lit(" (memoria)"));
                                            sco_path_click = true;
                                        }
                                    }
                                }
                            }
                        }
                        if (!sco_path_click) {
                        const bool imgui_ctrl = ImGui::GetIO().KeyCtrl;
                        const bool imgui_shift = ImGui::GetIO().KeyShift;
                        const bool add_mod = ctrl_held || shift_held || imgui_ctrl || imgui_shift;
                        const bool add_to_group =
                            add_mod || sli_bake_pick ||
                            (ev.tool == ui::EditorTool::Spline && panel.imgui_state().spline_multi_pick) ||
                            (ev.tool == ui::EditorTool::Object && panel.imgui_state().object_multi_pick);
                        // Seed group from the current primary pick so Ctrl/multi doesn't drop the first.
                        auto seed_primary_into_group = [&]() {
                            if (selected_object >= 0 &&
                                static_cast<std::size_t>(selected_object) < edit_objects.size() &&
                                std::find(group_sel_obj.begin(), group_sel_obj.end(), selected_object) ==
                                    group_sel_obj.end()) {
                                group_sel_obj.push_back(selected_object);
                                group_sel_obj_ids.push_back(
                                    edit_objects[static_cast<std::size_t>(selected_object)].id);
                            }
                            if (selected_spline >= 0 &&
                                static_cast<std::size_t>(selected_spline) < edit_splines.size() &&
                                std::find(group_sel_spl.begin(), group_sel_spl.end(), selected_spline) ==
                                    group_sel_spl.end()) {
                                group_sel_spl.push_back(selected_spline);
                                group_sel_spl_ids.push_back(
                                    edit_splines[static_cast<std::size_t>(selected_spline)].id);
                            }
                        };
                        bool autofill_click_consumed = false;
                        if (sco_path_edit.active && sco_path_edit.aa_mode) {
                            // the path editor's AA picks in its own overlay (on what is drawn, live): here the click
                            // is only kept from selecting something else
                            autofill_click_consumed = true;
                        } else if (autofill_path_mode &&
                            (ev.tool == ui::EditorTool::Spline || sco_path_edit.aa_mode)) {
                            float wvp_af[16]{};
                            camera.build_world_view_proj(aspect, wvp_af);
                            auto pick = pick_path_endpoint_near_mouse(static_cast<float>(lmb_down_x),
                                                                            static_cast<float>(lmb_down_y), fw, fh,
                                                                            wvp_af);
                            // The path editor: the active .sco's endpoints come from its LIVE paths (the rails / GPU
                            // pick still show where an edited path was when it was loaded - AA joined to the old end)
                            if (sco_path_edit.active && pick.valid && pick.from_object && pick.owner_id == sco_path_edit.object_id)
                                pick = {};
                            // CPU: nearest live path endpoint of the active .sco (the "bolita"),
                            // so AA grabs the endpoint under the cursor instead of a neighbouring path.
                            if (sco_path_edit.active) {
                                const auto gpu_pick = pick;
                                pick = {};
                                map::MapObjectInst* aobj = nullptr;
                                for (auto& o : edit_objects)
                                    if (o.id == sco_path_edit.object_id) {
                                        aobj = &o;
                                        break;
                                    }
                                if (aobj) {
                                    const float ath = sco_obj_th(*aobj);
                                    const XMMATRIX awm = sco_world_matrix(*aobj, nullptr, ath, 0.f, 0.f);
                                    float bd = 44.f * 44.f;
                                    for (int pi = 0; pi < static_cast<int>(sco_path_edit.paths.size()); ++pi) {
                                        const auto& sp = sco_path_edit.paths[static_cast<std::size_t>(pi)];
                                        map::SplineInst mini = sco::sco_path_to_spline_inst(sp);
                                        mini.length = (std::max)(0.05f, std::abs(sp.length));
                                        for (int e = 0; e < 2; ++e) {
                                            const auto lp = spline::evaluate_spline(mini, e ? mini.length : 0.f);
                                            DirectX::XMFLOAT3 w{};
                                            DirectX::XMStoreFloat3(&w, xform_point(awm, lp.x, lp.y, lp.z));
                                            const float d = screen_dist2(w.x, w.y, w.z,
                                                                         static_cast<float>(lmb_down_x),
                                                                         static_cast<float>(lmb_down_y), fw, fh, wvp_af);
                                            if (d < bd) {
                                                bd = d;
                                                pick.valid = true;
                                                pick.owner_id = sco_path_edit.object_id;
                                                pick.from_object = true;
                                                pick.path_index = pi;
                                                pick.is_start = (e == 0);
                                                pick.x = w.x;
                                                pick.y = w.y;
                                                pick.z = w.z;
                                                pick.heading_deg = lp.heading_rad * (180.f / 3.14159265f) +
                                                                   aobj->rotation_deg.x;
                                            }
                                        }
                                    }
                                }
                                if (!pick.valid) pick = gpu_pick; // (another object's / spline's path end)
                            }
                            // .sco path editor, second click: off any endpoint the path ends on the ground there
                            if (!pick.valid && sco_path_edit.active && autofill_path_stage == 1 && autofill_path_a.valid &&
                                autofill_path_a.from_object) {
                                camera.ground_z = camera.target_z;
                                if (const auto gh = camera.hit_ground_xy(static_cast<float>(lmb_down_x),
                                                                         static_cast<float>(lmb_down_y), fw, fh)) {
                                    pick.valid = true;
                                    pick.from_object = false;
                                    pick.owner_id = 0;
                                    pick.path_index = -1;
                                    pick.x = gh->x;
                                    pick.y = gh->y;
                                    pick.z = sample_terrain_editor_xy(gh->x, gh->y);
                                }
                            }
                            if (pick.valid) {
                                if (autofill_path_stage == 0) {
                                    autofill_path_a = pick;
                                    sco_path_edit.aa_a = pick; // drawn in the overlay (pink ring)
                                    autofill_path_stage = 1;
                                    if (!pick.from_object) {
                                        for (std::size_t i = 0; i < edit_splines.size(); ++i) {
                                            if (edit_splines[i].id != pick.owner_id) continue;
                                            selected_spline = static_cast<int>(i);
                                            selected_object = -1;
                                            sticky_sli_path = edit_splines[i].sli_path;
                                            panel.remember_catalog_path(sticky_sli_path);
                                            show_spline_at(i);
                                            break;
                                        }
                                    }
                                    panel.set_status(omsi::ui::i18n::tr_lit("Path autofill: click destination path endpoint (src id=") +
                                                     std::to_string(pick.owner_id) + ")");
                                } else if (autofill_path_a.from_object && sco_path_edit.active) {
                                    // .sco: the new path ends where the user clicked (endpoint or ground), no
                                    // "join at start / end" question; AA keeps chaining from the new path's end
                                    autofill_path_b = pick;
                                    autofill_path_endpoints();
                                } else {
                                    // Second pick: ask which side of the target to join (start/end).
                                    autofill_path_b = pick;
                                    aa_join_pending = true;
                                }
                                SetFocus(glfw_hwnd);
                                autofill_click_consumed = true;
                            } else if (sco_path_edit.active) {
                                panel.set_status(omsi::ui::i18n::tr_lit("AA: clic en el extremo de un path (la bolita rosa aparece al acercar el mouse)"));
                                autofill_click_consumed = true;
                            } else {
                                // Click vacío / fuera de path → cancelar AA y seguir a selección normal.
                                autofill_path_mode = false;
                                autofill_path_stage = 0;
                                autofill_path_a = {};
                                autofill_path_b = {};
                                panel.set_status(omsi::ui::i18n::tr_lit("Path autofill cancelado (click vacío)"));
                                log::info("editor path autofill cancelled (empty click)");
                            }
                        }
                        if (!autofill_click_consumed && autofill_spline_ends && selected_spline >= 0 &&
                            ev.tool == ui::EditorTool::Spline) {
                            const int mk = pick_spline_end_marker(static_cast<float>(lmb_down_x),
                                                                  static_cast<float>(lmb_down_y), fw, fh, wvp_pick);
                            if (mk >= 0) {
                                float tx = 0.f, ty = 0.f, tz = 0.f, th = 0.f;
                                if (marker_pose(end_markers[static_cast<std::size_t>(mk)], tx, ty, tz, th)) {
                                    autofill_from_selection_to(tx, ty, tz, th,
                                                               end_markers[static_cast<std::size_t>(mk)].is_start);
                                    SetFocus(glfw_hwnd);
                                    autofill_click_consumed = true;
                                }
                            } else {
                                // Click vacío u otra zona → cancelar A y permitir seleccionar otra spline.
                                autofill_spline_ends = false;
                                panel.set_autofill(false);
                                panel.set_status(omsi::ui::i18n::tr_lit("Autofill cancelado (click vacío)"));
                                log::info("editor spline autofill cancelled (empty click)");
                            }
                        }
                        if (autofill_click_consumed) {
                            // ya manejado
                        } else if (sco_path_edit.active && ev.tool != ui::EditorTool::Spline) {
                            // LMB vacío: no deseleccionar ni salir de paths .sco
                        } else if (ev.tool == ui::EditorTool::TrafficRules) {
                            // Only path rails are interactive in Traffic Rules (OMSI).
                            const int rail = pick_path_rail(static_cast<float>(lmb_down_x),
                                                            static_cast<float>(lmb_down_y), fw, fh, wvp_pick,
                                                            show_path_rails);
                            if (rail >= 0) {
                                selected_spline = -1;
                                selected_object = -1;
                                // (painted by the press already, unless that found none there or it only chooses: Alt)
                                const bool paint_now = !traffic_press_undo;
                                const bool own_step = paint_now && !(GetAsyncKeyState(VK_MENU) & 0x8000);
                                if (own_step) push_undo("traffic_paint"), traffic_press_changed = false;
                                const bool painted = !paint_now || paint_path_rail_fast(rail);
                                if (own_step && !traffic_press_changed) pop_undo("traffic_same");
                                if (painted) {
                                    paint_drag_last_rail = rail;
                                    panel.set_status(omsi::ui::i18n::tr_lit("Painted path ") + std::to_string(
                                        path_rails[static_cast<std::size_t>(rail)].path_index));
                                }
                            }
                        } else if (ev.tool == ui::EditorTool::Spline) {
                            // Si el press fue sobre una bola/nodo, no re-seleccionar el body.
                            if (node_click_suppress_body_pick) {
                                node_click_suppress_body_pick = false;
                                selected_path_rail = -1;
                                panel.hide_path_rule();
                                // Mantener selected_spline=-1 y chain_sel del nodo
                            } else {
                            const int best = pick_spline_index(static_cast<float>(lmb_down_x),
                                                               static_cast<float>(lmb_down_y), fw, fh, wvp_pick);
                            selected_path_rail = -1;
                            panel.hide_path_rule();
                            if (add_to_group && best >= 0) {
                                seed_primary_into_group();
                                const auto sid = edit_splines[static_cast<std::size_t>(best)].id;
                                const bool multi_only = panel.imgui_state().spline_multi_pick;
                                const auto it = std::find(group_sel_spl.begin(), group_sel_spl.end(), best);
                                if (it != group_sel_spl.end()) {
                                    // Multi mode only grows; Ctrl/Shift without multi still toggles off.
                                    if (!multi_only) {
                                        group_sel_spl.erase(it);
                                        group_sel_spl_ids.erase(
                                            std::remove(group_sel_spl_ids.begin(), group_sel_spl_ids.end(), sid),
                                            group_sel_spl_ids.end());
                                    }
                                } else {
                                    group_sel_spl.push_back(best);
                                    group_sel_spl_ids.push_back(sid);
                                }
                                selected_spline = best;
                                selected_object = -1;
                                sticky_sli_path = edit_splines[static_cast<std::size_t>(best)].sli_path;
                                panel.remember_catalog_path(sticky_sli_path);
                                show_spline_at(static_cast<std::size_t>(best));
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo: ") + std::to_string(group_sel_obj.size()) + " obj, " +
                                                 std::to_string(group_sel_spl.size()) +
                                                 (multi_only ? " spl (multi+)" : " spl (Ctrl/Shift+click)"));
                            } else if (!add_to_group && (!group_sel_obj.empty() || !group_sel_spl.empty())) {
                                if (best < 0 && !sli_bake_pick) {
                                    group_sel_obj.clear();
                                    group_sel_spl.clear();
                                    group_sel_obj_ids.clear();
                                    group_sel_spl_ids.clear();
                                    selected_spline = -1;
                                    selected_object = -1;
                                    panel.set_selection_text("(none)");
                                    panel.set_status(omsi::ui::i18n::tr_lit("Grupo deseleccionado"));
                                    editor_log::event("SHIFT_S_CLEAR", session_state());
                                } else {
                                    panel.set_status(omsi::ui::i18n::tr_lit("Grupo activo (") +
                                                     std::to_string(group_sel_obj.size()) + "+" +
                                                     std::to_string(group_sel_spl.size()) +
                                                     omsi::ui::i18n::tr_lit("): click vacio/Esc=soltar, G=mover"));
                                }
                            } else if (add_to_group && best < 0) {
                                // Multi-select / Ctrl+Shift+click: empty click keeps the group.
                            } else {
                                if (best >= 0) {
                                    group_sel_obj.clear();
                                    group_sel_spl.clear();
                                    group_sel_obj_ids.clear();
                                    group_sel_spl_ids.clear();
                                    selected_spline = best;
                                    selected_object = -1;
                                    show_spline_at(static_cast<std::size_t>(best));
                                } else {
                                    selected_spline = -1;
                                    selected_object = -1;
                                    if (!sticky_sli_path.empty()) {
                                        panel.remember_catalog_path(sticky_sli_path);
                                        panel.set_selection_text(omsi::ui::i18n::tr_lit("Plantilla: ") +
                                                                 omsi::path_utf8(sticky_sli_path.filename()) +
                                                                 " (N=nuevo)");
                                    } else {
                                        panel.set_selection_text("(none)");
                                    }
                                }
                            }
                            } // end else (!node_click_suppress_body_pick)
                        } else if (ev.tool == ui::EditorTool::Object) {
                            // Respect the active tool / selection mode: Alt+LMB (orbit), RMB drags and any live
                            // gizmo (edit_mode) are not selection clicks. A real click also needs a still cursor.
                            const bool alt_sel = (GetAsyncKeyState(VK_LMENU) & 0x8000) != 0 ||
                                                 (GetAsyncKeyState(VK_RMENU) & 0x8000) != 0;
                            const bool rmb_sel = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
                            const bool sel_click = !alt_sel && !rmb_sel && !bus_drive_active && edit_mode == EditMode::None &&
                                                   ddx * ddx + ddy * ddy < 36.f;
                            if (sel_click && ddx * ddx + ddy * ddy < 36.f) {
                                int best_ep = -1;
                                {
                                    static std::vector<std::size_t> ep_cand;
                                    ep_cand.clear();
                                    ep_cand.reserve(entry_chunks.size());
                                    for (const auto& e : entry_chunks) {
                                        if (e.visible) ep_cand.push_back(e.chunk);
                                    }
                                    float ep_t = 1e30f;
                                    if (!ep_cand.empty()) {
                                        if (const auto hitc = renderer.pick_chunk(
                                                static_cast<float>(lmb_down_x), static_cast<float>(lmb_down_y),
                                                static_cast<std::uint32_t>(fw), static_cast<std::uint32_t>(fh),
                                                wvp_pick, false, ep_cand.data(), ep_cand.size(), &ep_t)) {
                                            for (std::size_t i = 0; i < entry_chunks.size(); ++i) {
                                                if (entry_chunks[i].chunk == *hitc) {
                                                    best_ep = static_cast<int>(i);
                                                    break;
                                                }
                                            }
                                        }
                                    }
                                }
                                if (best_ep < 0) {
                                    if (const auto hit = camera.hit_ground_xy(static_cast<float>(lmb_down_x),
                                                                              static_cast<float>(lmb_down_y), fw, fh)) {
                                        float best_d2 = 36.f;
                                        for (std::size_t i = 0; i < entry_chunks.size(); ++i) {
                                            const auto& e = entry_chunks[i];
                                            // hit_ground_xy is editor space; entry_chunks store world space.
                                            const float dx = (hit->x + tile_ox) - e.world_x;
                                            const float dy = (hit->y + tile_oy) - e.world_y;
                                            const float d2 = dx * dx + dy * dy;
                                            if (d2 < best_d2) {
                                                best_d2 = d2;
                                                best_ep = static_cast<int>(i);
                                            }
                                        }
                                    }
                                }
                                if (best_ep >= 0) {
                                        selected_entrypoint = best_ep;
                                        selected_object = -1;
                                        selected_spline = -1;
                                        const auto& ep =
                                            cfg.global.entrypoints[static_cast<std::size_t>(
                                                entry_chunks[static_cast<std::size_t>(best_ep)].ep_index)];
                                        panel.set_selection_text("entrypoint id=" + std::to_string(ep.id) + " " +
                                                                 ep.name);
                                        panel.set_status(omsi::ui::i18n::tr_lit("Entrypoint seleccionado — G=mover"));
                                        SetFocus(glfw_hwnd);
                                        continue;
                                }
                            }
                            const int best = (!sel_click || sco_path_edit.active || edit_mode == EditMode::Mesh)
                                                 ? -1
                                                 : pick_object_index(static_cast<float>(lmb_down_x),
                                                                     static_cast<float>(lmb_down_y), fw, fh, wvp_pick);
                            // A forest instance / GroundCover (grass) may be the thing under the cursor: those are
                            // not edit_objects, so the click handler of the BeamNG module already selected them and
                            // this branch must not clear / overwrite that selection.
                            const bool other_sel = bng_veg_owns_lmb ||
                                                   (best < 0 && (bng_forest_pick_won || bng_gc_pick_won || ai_pick_won));
                            // an AI car: its details / delete window (it is no edit_object)
                            if (sel_click) {
                                if (best < 0 && ai_pick_won) {
                                    ai_selected_id = ai_pick_id;
                                    panel.set_status(omsi::ui::i18n::tr_lit("Auto IA seleccionado: Supr = borrar, ventana Auto IA = detalles"));
                                } else {
                                    ai_selected_id = 0;
                                }
                            }
                            selected_path_rail = -1;
                            panel.hide_path_rule();
                            if (sel_click && !other_sel) {
                            if (add_to_group && best >= 0) {
                                seed_primary_into_group();
                                const auto oid = edit_objects[static_cast<std::size_t>(best)].id;
                                const bool multi_only = panel.imgui_state().object_multi_pick;
                                const auto it = std::find(group_sel_obj.begin(), group_sel_obj.end(), best);
                                if (it != group_sel_obj.end()) {
                                    if (!multi_only) {
                                        group_sel_obj.erase(it);
                                        group_sel_obj_ids.erase(
                                            std::remove(group_sel_obj_ids.begin(), group_sel_obj_ids.end(), oid),
                                            group_sel_obj_ids.end());
                                    }
                                } else {
                                    group_sel_obj.push_back(best);
                                    group_sel_obj_ids.push_back(oid);
                                }
                                selected_object = best;
                                selected_spline = -1;
                                sticky_sco_path = edit_objects[static_cast<std::size_t>(best)].sco_path;
                                panel.remember_catalog_path(sticky_sco_path);
                                if (const auto ei =
                                        spline_attach_entry_for_object(edit_objects[static_cast<std::size_t>(best)].id))
                                    select_spline_attachment_entry(*ei);
                                else
                                    show_object_at(static_cast<std::size_t>(best));
                                panel.set_status(omsi::ui::i18n::tr_lit("Grupo: ") + std::to_string(group_sel_obj.size()) + " obj, " +
                                                 std::to_string(group_sel_spl.size()) +
                                                 (multi_only ? " spl (multi+)" : " spl (Ctrl+click)"));
                            } else if (add_to_group && best < 0) {
                                // Multi-select: empty click keeps the group.
                            } else if (!group_sel_obj.empty() || !group_sel_spl.empty()) {
                                if (best < 0) {
                                    group_sel_obj.clear();
                                    group_sel_spl.clear();
                                    group_sel_obj_ids.clear();
                                    group_sel_spl_ids.clear();
                                    selected_object = -1;
                                    selected_spline = -1;
                                    panel.set_selection_text("(none)");
                                    panel.set_status(omsi::ui::i18n::tr_lit("Grupo deseleccionado"));
                                    editor_log::event("SHIFT_S_CLEAR", session_state());
                                } else {
                                    panel.set_status(omsi::ui::i18n::tr_lit("Grupo activo (") +
                                                     std::to_string(group_sel_obj.size()) + "+" +
                                                     std::to_string(group_sel_spl.size()) +
                                                     omsi::ui::i18n::tr_lit("): click vacio/Esc=soltar, G=mover"));
                                }
                            } else {
                                if (best >= 0) {
                                    // Properties: only on a double click (same object within 400 ms) or when the
                                    // selection really changed. Re-clicking the selected object used to reopen /
                                    // re-stomp the properties box on every click.
                                    static double s_sel_click_t = 0.0;
                                    static int s_sel_click_i = -1;
                                    const double click_now = glfwGetTime();
                                    const bool same_sel = selected_object == best;
                                    const bool dbl_click = same_sel && s_sel_click_i == best &&
                                                           (click_now - s_sel_click_t) < 0.40;
                                    s_sel_click_t = click_now;
                                    s_sel_click_i = best;
                                    selected_object = best;
                                    selected_spline = -1;
                                    if (!same_sel || dbl_click) {
                                        if (const auto ei = spline_attach_entry_for_object(
                                                edit_objects[static_cast<std::size_t>(best)].id))
                                            select_spline_attachment_entry(*ei);
                                        else
                                            show_object_at(static_cast<std::size_t>(best));
                                    }
                                    // TTData / Station Links (memory — Save mapa writes disk)
                                    {
                                        extern int g_omsi_tt_mode;
                                        extern int g_omsi_sl_mode;
                                        auto& man = omsi::tt::global_tt_man();
                                        const auto oid = edit_objects[static_cast<std::size_t>(best)].id;
                                        const bool sl_set = panel.current_tool() == ui::EditorTool::StationLinks &&
                                                            (g_omsi_sl_mode == 0 || g_omsi_sl_mode == 1);
                                        const bool tt_there =
                                            (g_omsi_tt_mode != 1 && g_omsi_tt_mode != 2 && !sl_set) || man.ensure_loaded(cfg.global.root);
                                        if (!tt_there) panel.set_status(omsi::ui::i18n::tr_lit("Leyendo los horarios del mapa..."));
                                        if (tt_there && g_omsi_tt_mode == 1) {
                                            if (man.selected_trip < 0 && !man.data.trips.empty())
                                                man.selected_trip = 0;
                                            std::string bname;
                                            std::int32_t tile_i = 0;
                                            const int bi = man.find_busstop_by_object(oid);
                                            if (bi >= 0) {
                                                bname = man.data.busstops[static_cast<std::size_t>(bi)].name;
                                                tile_i = man.data.busstops[static_cast<std::size_t>(bi)].tile_index;
                                            }
                                            if (man.add_trip_busstop(man.selected_trip, oid, bname, tile_i,
                                                                     man.selected_track_entry)) {
                                                panel.set_tt_from_man();
                                                panel.set_status("TT +station id=" + std::to_string(oid) + omsi::ui::i18n::tr_lit(" (memoria)"));
                                            }
                                            else
                                                panel.set_status(omsi::ui::i18n::tr_lit("TT Add Station: crea/selecciona un trip"));
                                        }
                                        if (tt_there && sl_set) {
                                            if (man.selected_stnlink < 0) man.add_stnlink();
                                            man.set_stnlink_busstop(man.selected_stnlink, oid, g_omsi_sl_mode == 0);
                                            panel.set_status(std::string("SL Set ") +
                                                             (g_omsi_sl_mode == 0 ? omsi::ui::i18n::tr_lit("Start") : omsi::ui::i18n::tr_lit("End")) +
                                                             " id=" + std::to_string(oid) + omsi::ui::i18n::tr_lit(" (memoria)"));
                                        }
                                        if (tt_there && g_omsi_tt_mode == 2) {
                                            omsi::tt::ui::global_ui().show_station_timetable(man, oid);
                                            panel.set_status(omsi::ui::i18n::tr_lit("Timetable of station ") + std::to_string(oid));
                                        }
                                    }
                                } else {
                                    selected_object = -1;
                                    selected_spline = -1;
                                    if (!sticky_sco_path.empty()) {
                                        panel.remember_catalog_path(sticky_sco_path);
                                        panel.set_selection_text(omsi::ui::i18n::tr_lit("Plantilla: ") +
                                                                 omsi::path_utf8(sticky_sco_path.filename()) +
                                                                 " (N=nuevo)");
                                    } else {
                                        panel.set_selection_text("(none)");
                                    }
                                }
                            }
                            } // end sel_click && !other_sel
                        } else if (!autofill_path_mode && (!group_sel_obj.empty() || !group_sel_spl.empty())) {
                            // Terrain / Traffic / etc.: empty click clears Shift+S group.
                            group_sel_obj.clear();
                            group_sel_spl.clear();
                            group_sel_obj_ids.clear();
                            group_sel_spl_ids.clear();
                            selected_object = -1;
                            selected_spline = -1;
                            panel.set_selection_text("(none)");
                            panel.set_status(omsi::ui::i18n::tr_lit("Grupo deseleccionado"));
                            editor_log::event("SHIFT_S_CLEAR", session_state());
                        }
                        }
                        }
                    }
                }
            }
            lmb_was = lmb;
        }

        editor_subphase_watch.reset();
        // Separate the large per-frame picking/highlight path from generic editor_logic
        // so a freeze report can name this block if a hit-test or scene walk stalls.
        std::optional<omsi::MainThreadWatchdog::Scope> interaction_pick_watch;
        interaction_pick_watch.emplace(main_watchdog.phase("interaction_pick_highlight"));
        if (ev.switch_map && !ev.switch_map_path.empty() && cfg.switch_map_out) {
            *cfg.switch_map_out = ev.switch_map_path;
            log::info("editor switch map -> " + omsi::path_utf8(ev.switch_map_path));
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }

        // Mesh tint highlight (selection/hover/marquee). Disabled: neon green/cyan flash when orbiting
        // was set_chunk_highlight with high G (e.g. marquee 0.25,0.95,1 and helparrow 0.2,0.95,1).
        // Pick/selection logic still runs; only the GPU tint is off.
        {
            auto _watch = main_watchdog.phase("sync_sco_path_edit");
            sync_sco_path_edit();
        }
        {
            auto _watch = main_watchdog.phase("interaction_chunk_highlights");
            renderer.clear_chunk_highlights();
            coop_reapply_tints(); // avatar colours, missing-asset cubes (cleared above every frame)
            const bool kMeshTintHighlight = !ui::all_ui_hidden(); // (a picture with no windows: nothing tinted under the mouse either)
            if (kMeshTintHighlight) {
                for (const std::size_t c : marquee.box_chunks)
                    renderer.set_chunk_highlight(c, 0.40f, 1.f, 0.85f, 0.35f); // marquee soft amber (was neon cyan)
                // [helparrow] — Unit128 special=8; cyan cue in editor (Objects tab only).
                if (ev.tool == ui::EditorTool::Object) {
                    const bool cam_drag_hl =
                        glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS ||
                        glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
                    if (!cam_drag_hl) {
                        // [PERF] Cache help_arrow chunk indices — avoids scanning all scene_places
                        // every frame (was ~1 ms on large maps). Rebuild only when scene size changes.
                        static std::vector<std::size_t> s_help_arrow_chunks;
                        static std::size_t s_help_arrow_gen = 0;
                        if (s_help_arrow_gen != scene_places.size()) {
                            s_help_arrow_chunks.clear();
                            for (std::size_t hi = 0; hi < scene_places.size(); ++hi) {
                                if (scene_places[hi].alive && scene_places[hi].help_arrow)
                                    s_help_arrow_chunks.push_back(hi);
                            }
                            s_help_arrow_gen = scene_places.size();
                        }
                        for (const auto idx : s_help_arrow_chunks) {
                            if (idx < scene_places.size() && scene_places[idx].alive && scene_places[idx].help_arrow)
                                renderer.set_chunk_highlight(scene_places[idx].chunk, 0.30f, 0.35f, 0.85f, 1.f);
                        }
                    }
                }
            }
            const bool object_tab_highlight =
                kMeshTintHighlight && !sco_path_edit.active &&
                (ev.tool == ui::EditorTool::Object || edit_mode == EditMode::AttachPickParent);
            const bool spline_tab_highlight =
                kMeshTintHighlight &&
                (ev.tool == ui::EditorTool::Spline || sco_path_edit.active ||
                 edit_mode == EditMode::AttachPickSpline || edit_mode == EditMode::TrimSpline);
            int hover_object = -1;
            int hover_spline = -1;
            int endpeg_spline = -1;
            int hover_path_rail = -1;
            autofill_hover_marker = -1;
            autofill_hover_path_marker = -1;
            path_align_hover_marker = -1;
            // (driving the bus: no hover on objects / splines / paths - the cursor is for the cab's [mouseevent]s)
            if (!over_ui && !bus_drive_active) {
                float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
                input::cursor_to_framebuffer(window, mx, my, fw, fh);
                const float aspect = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                float wvp_pick[16]{};
                camera.build_world_view_proj(aspect, wvp_pick);
                // [PERF] Object hover pick throttle. pick_object_index runs a full ray/triangle pass
                // over the candidate chunks, yet it was repeated every frame even when neither the
                // cursor nor the pick context changed. Re-pick only when the mouse moved more than
                // 2 px, the tool/edit-mode/hidden-set changed, or every 4th frame; otherwise reuse
                // the previous index (same result, at most 3 frames stale).
                static float s_hov_mx = -1.e9f, s_hov_my = -1.e9f;
                static int s_hov_key = -1;
                static std::size_t s_hov_hid_n = static_cast<std::size_t>(-1);
                static int s_hov_result = -1;
                static std::uint32_t s_hov_age = 0;
                auto pick_object_index_throttled = [&](float pmx, float pmy, float pfw, float pfh,
                                                       const float* pwvp) -> int {
                    const int key = static_cast<int>(ev.tool) * 256 + static_cast<int>(edit_mode);
                    const std::size_t hid_n = panel.imgui_state().hidden_object_ids.size();
                    const bool moved = std::abs(pmx - s_hov_mx) > 2.f || std::abs(pmy - s_hov_my) > 2.f;
                    const bool ctx_changed = key != s_hov_key || hid_n != s_hov_hid_n;
                    if (!moved && !ctx_changed && ++s_hov_age < 4) return s_hov_result;
                    // (moving: a full ray/triangle pass every frame took ~400 fps down to ~110 just moving the mouse;
                    //  hover at ~30 Hz looks the same)
                    static auto s_hov_t = std::chrono::steady_clock::time_point{};
                    if (!ctx_changed && std::chrono::steady_clock::now() - s_hov_t < std::chrono::milliseconds(33))
                        return s_hov_result;
                    s_hov_t = std::chrono::steady_clock::now();
                    s_hov_age = 0;
                    s_hov_mx = pmx;
                    s_hov_my = pmy;
                    s_hov_key = key;
                    s_hov_hid_n = hid_n;
                    s_hov_result = pick_object_index(pmx, pmy, pfw, pfh, pwvp);
                    return s_hov_result;
                };
                // The path under the cursor the same way: 30 times a second while the cursor or the view moves, 4 times
                // while both stay (rails may still be arriving). The rail found is kept by its chunk: an index means
                // another rail once some were dropped.
                auto pick_path_rail_throttled = [&](bool rails_on) -> int {
                    static auto s_rh_t = std::chrono::steady_clock::time_point{};
                    static float s_rh_in[18]{};
                    static int s_rh_res = -1;
                    static std::size_t s_rh_chunk = 0;
                    if (!rails_on) return -1;
                    float rh_in[18]{};
                    std::memcpy(rh_in, wvp_pick, 16 * sizeof(float));
                    rh_in[16] = mx;
                    rh_in[17] = my;
                    const auto now_rh = std::chrono::steady_clock::now();
                    const bool still = std::memcmp(rh_in, s_rh_in, sizeof rh_in) == 0;
                    const bool valid = s_rh_res < 0 || (static_cast<std::size_t>(s_rh_res) < path_rails.size() &&
                                                        path_rails[static_cast<std::size_t>(s_rh_res)].alive &&
                                                        path_rails[static_cast<std::size_t>(s_rh_res)].chunk == s_rh_chunk);
                    if (valid && now_rh - s_rh_t < std::chrono::milliseconds(still ? 250 : 33)) return s_rh_res;
                    s_rh_t = now_rh;
                    std::memcpy(s_rh_in, rh_in, sizeof rh_in);
                    s_rh_res = pick_path_rail(mx, my, fw, fh, wvp_pick, true);
                    if (s_rh_res >= 0) s_rh_chunk = path_rails[static_cast<std::size_t>(s_rh_res)].chunk;
                    return s_rh_res;
                };
                const bool ctrl_held = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                const bool cam_drag = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS ||
                                      glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
                // Native path drag tick (G / R / RR): follow the mouse on the ground plane.
                if (sco_path_edit.active &&
                    (sco_path_edit.moving || sco_path_edit.rotating || sco_path_edit.following) && !cam_drag) {
                    if (const auto hit = camera.hit_ground_xy(mx, my, fw, fh)) {
                        // Editor space (same as the loop_03 drag tick); apply_sco_path_hit expects it.
                        apply_sco_path_hit(hit->x, hit->y, hit->z);
                    }
                }
                if (autofill_spline_ends && selected_spline >= 0 && ev.tool == ui::EditorTool::Spline) {
                    autofill_hover_marker = pick_spline_end_marker(mx, my, fw, fh, wvp_pick);
                    if (autofill_hover_marker >= 0 && hand_cursor)
                        glfwSetCursor(window, hand_cursor);
                    else
                        glfwSetCursor(window, nullptr);
                } else if (edit_mode == EditMode::Grab && ctrl_held &&
                           (selected_spline >= 0 || selected_object >= 0)) {
                    path_align_hover_marker =
                        pick_path_marker_index_near_mouse(mx, my, fw, fh, wvp_pick);
                    if (path_align_hover_marker >= 0 && hand_cursor)
                        glfwSetCursor(window, hand_cursor);
                    else
                        glfwSetCursor(window, nullptr);
                } else {
                    glfwSetCursor(window, nullptr);
                    if (edit_mode == EditMode::Mesh) {
                        hover_object = -1;
                        hover_spline = -1;
                        hover_path_rail = -1;
                    } else if (ev.tool == ui::EditorTool::TracksTrips || ev.tool == ui::EditorTool::StationLinks) {
                        extern int g_omsi_tt_mode;
                        extern int g_omsi_sl_mode;
                        const bool tt_p = (ev.tool == ui::EditorTool::TracksTrips && g_omsi_tt_mode == 0) ||
                                          (ev.tool == ui::EditorTool::StationLinks && g_omsi_sl_mode == 2);
                        const bool tt_s = (ev.tool == ui::EditorTool::TracksTrips && g_omsi_tt_mode >= 1) ||
                                          (ev.tool == ui::EditorTool::StationLinks && g_omsi_sl_mode <= 1);
                        if (tt_p && !cam_drag) {
                            hover_path_rail = pick_path_rail_throttled(true);
                            if (hover_path_rail >= 0 && hand_cursor) glfwSetCursor(window, hand_cursor);
                        } else if (tt_s && !cam_drag) {
                            const int hb = pick_object_index_throttled(mx, my, fw, fh, wvp_pick);
                            if (hb >= 0 && static_cast<std::size_t>(hb) < edit_objects.size()) {
                                const auto sm = sco::load_sco(edit_objects[static_cast<std::size_t>(hb)].sco_path);
                                if (sm && sm->special == sco::ScoSpecial::Busstop) {
                                    hover_object = hb;
                                    if (hand_cursor) glfwSetCursor(window, hand_cursor);
                                }
                            }
                        }
                    } else if (ev.tool == ui::EditorTool::TrafficRules) {
                        hover_path_rail = pick_path_rail_throttled(show_path_rails);
                        if (hover_path_rail >= 0 && hand_cursor) glfwSetCursor(window, hand_cursor);
                    } else if (sco_path_edit.active) {
                        // Native path editor: hover the rails directly.
                        hover_path_rail = pick_path_rail_throttled(true);
                        if (hover_path_rail >= 0 && hand_cursor) glfwSetCursor(window, hand_cursor);
                    } else if (edit_mode == EditMode::AttachPickSpline ||
                               (ev.tool == ui::EditorTool::Spline && edit_mode != EditMode::Mesh &&
                                !autofill_path_mode)) {
                        // (AA path autofill: only path ends hover - no spline / node hover)
                        // Attach-to-spline must hover real [spline]/[spline_h], not SCO attachments.
                        if (!cam_drag)
                        {
                            // same 30 Hz limit as the object hover (it ran a full spline pick every frame)
                            static auto s_hs_t = std::chrono::steady_clock::time_point{};
                            static int s_hs_res = -1;
                            static std::size_t s_hs_n = 0;
                            const auto now_hs = std::chrono::steady_clock::now();
                            if (now_hs - s_hs_t >= std::chrono::milliseconds(33) || s_hs_n != edit_splines.size()) {
                                s_hs_t = now_hs;
                                s_hs_n = edit_splines.size();
                                s_hs_res = pick_spline_index(mx, my, fw, fh, wvp_pick);
                            }
                            hover_spline = (s_hs_res >= 0 && static_cast<std::size_t>(s_hs_res) < edit_splines.size()) ? s_hs_res : -1;
                        }
                        if (edit_mode == EditMode::AttachPickSpline && hover_spline >= 0 && hand_cursor)
                            glfwSetCursor(window, hand_cursor);
} else if (edit_mode == EditMode::AttachPickParent ||
                                (ev.tool == ui::EditorTool::Object && edit_mode != EditMode::Mesh &&
                                 !sco_path_edit.active)) {
                        if (!cam_drag)
                            hover_object = pick_object_index_throttled(mx, my, fw, fh, wvp_pick);
                        // The throttled pick can return a cached index up to 3 frames old. While a stream
                        // diff runs (PrepLists) edit_objects is moved into the bg job and is EMPTY, so a stale
                        // index read edit_objects[idx] from a null buffer -> the recurring AV at PrepLists begin.
                        if (hover_object >= 0 && static_cast<std::size_t>(hover_object) >= edit_objects.size())
                            hover_object = -1;
                        if (edit_mode == EditMode::AttachPickParent && hover_object >= 0 && hand_cursor)
                            glfwSetCursor(window, hand_cursor);
                    }
                    // Path rails: hover/pick ONLY in Traffic Rules (or native SCO path editor).
                    // Tile / Object / Spline tools must not highlight or click paths.
                }
                if (!cam_drag && ev.tool == ui::EditorTool::Spline && !sco_path_edit.active && !bus_drive_active &&
                    edit_mode != EditMode::Mesh && !autofill_path_mode)
                    endpeg_spline = pick_spline_index(mx, my, fw, fh, wvp_pick);
                if (autofill_path_mode) {
                    autofill_hover_path_marker =
                        pick_path_marker_index_near_mouse(mx, my, fw, fh, wvp_pick);
                    const auto pp = pick_path_endpoint_near_mouse(mx, my, fw, fh, wvp_pick);
                    if ((autofill_hover_path_marker >= 0 || pp.valid) && hand_cursor)
                        glfwSetCursor(window, hand_cursor);
                }
            } else {
                glfwSetCursor(window, nullptr);
            }

            // (not at the wheel: the splines' end marks worked out and drawn over the road every picture)
            const bool spline_tab = (ev.tool == ui::EditorTool::Spline) && !bus_drive_active;
            const bool path_aa = sco_path_edit.aa_mode || (autofill_path_mode && sco_path_edit.active);
            const bool markers_active = (spline_tab || path_aa) && edit_mode != EditMode::Mesh;
            const bool hide_nodes = panel.imgui_state().hide_nodes;
            const bool arrows_3d = panel.imgui_state().arrows_3d && !hide_nodes;
            // (spline id, end) -> highlight kind: 1 shown, 2 hovered, 3 selected
            std::unordered_map<std::int64_t, int> want_arrow3d;
            {
                static bool s_were = true;
                static std::size_t s_n = 0;
                static std::uint32_t s_turn = 0;
                if (!markers_active && (s_were || s_n != end_markers.size() || (++s_turn & 63u) == 0)) {
                    for (const auto& mk : end_markers) {
                        if (mk.alive) renderer.set_chunk_visible(mk.chunk, false);
                    }
                }
                s_were = markers_active;
                s_n = end_markers.size();
            }
            std::int32_t hover_spline_id = -1;
            std::int32_t selected_spline_id = -1;
            if (hover_spline >= 0 && static_cast<std::size_t>(hover_spline) < edit_splines.size())
                hover_spline_id = edit_splines[static_cast<std::size_t>(hover_spline)].id;
            if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
                selected_spline_id = edit_splines[static_cast<std::size_t>(selected_spline)].id;

            // Only the hovered/selected spline needs end markers. Previously grad mode created
            // markers for EVERY spline (visible all over the map, and O(all splines) per frame).
            if (spline_tab || path_aa) {
                if (spline_tab) {
                    if (hover_spline >= 0 && static_cast<std::size_t>(hover_spline) < edit_splines.size())
                        ensure_spline_end_markers(edit_splines[static_cast<std::size_t>(hover_spline)]);
                    if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
                        ensure_spline_end_markers(edit_splines[static_cast<std::size_t>(selected_spline)]);
                }
                sync_all_end_markers();
            }
            if (markers_active) {
            for (const auto& mk : end_markers) {
                if (!mk.alive) continue;
                bool show = false;
                if (!spline_tab && !path_aa) {
                    show = false;
                } else if (mk.is_path) {
                    // No path balls: in AA the end of the path rail itself lights up (drawn in the ImGui pass,
                    // "AA rail end highlight"); outside AA path ends are never highlighted.
                    show = false;
                } else if (mk.from_object) {
                    show = path_aa && mk.owner_id == sco_path_edit.object_id;
                } else {
                    // Spline end nodes: only in the Spline tab, and only for the spline under the
                    // cursor or the selected one — never for every spline / prev / next ids.
                    const bool hovered = hover_spline_id >= 0 && mk.owner_id == hover_spline_id;
                    const bool selected = selected_spline_id >= 0 && mk.owner_id == selected_spline_id;
                    show = spline_tab && (hovered || selected);
                }
                // Vista > Ocultar nodos (the autofill AA ball of the selected spline stays)
                if (hide_nodes && !(autofill_spline_ends && !mk.from_object && selected_spline_id >= 0 &&
                                    mk.owner_id == selected_spline_id))
                    show = false;
                if (arrows_3d && show && !mk.from_object) {
                    // path sphere + spline arrow of this end -> one 3D arrow
                    const bool sel = selected_spline_id >= 0 && mk.owner_id == selected_spline_id;
                    const bool hov = hover_spline_id >= 0 && mk.owner_id == hover_spline_id;
                    int& kind = want_arrow3d[arrow3d_key(mk.owner_id, mk.is_start)];
                    kind = (std::max)(kind, sel ? 3 : hov ? 2 : 1);
                    show = false;
                }
                renderer.set_chunk_visible(mk.chunk, show);
                if (!show) continue;
                if (mk.is_path) {
                    const bool sel = selected_spline_id >= 0 && mk.owner_id == selected_spline_id;
                    const bool hov = hover_spline_id >= 0 && mk.owner_id == hover_spline_id;
                    if (sel)
                        renderer.set_chunk_highlight(mk.chunk, 1.f, 0.2f, 0.45f, 1.f);
                    else if (hov)
                        renderer.set_chunk_highlight(mk.chunk, 0.85f, 0.45f, 0.95f, 0.95f);
                    else
                        renderer.set_chunk_highlight(mk.chunk, 0.55f, 0.75f, 0.95f, 0.85f);
                } else {
                    float ax = 0.f, ay = 0.f, az = 0.f, heading = 0.f;
                    if (!mk.from_object) {
                        for (const auto& s : edit_splines) {
                            if (s.id != mk.owner_id) continue;
                            const auto samp =
                                spline::evaluate_spline(s, mk.is_start ? 0.f : s.length);
                            ax = samp.x;
                            ay = samp.y;
                            az = samp.z + kArrowFloatZ;
                            heading = samp.heading_rad;
                            break;
                        }
                        // Direction arrow: fixed ~1% of screen (scales with camera.radius).
                        // world_size ≈ pct * 1.15 * orbit_radius  (FOV~60° approximation)
                        float arrow_scl = camera.radius * 0.0115f;
                        if (arrow_scl < 0.12f) arrow_scl = 0.12f;
                        if (arrow_scl > 30.f) arrow_scl = 30.f;
                        const auto wt = store_world_transposed(
                            arrow_world_matrix(ax, ay, az, heading, arrow_scl));
                        renderer.set_chunk_world_matrix(mk.chunk, wt.data());
                    }
                    const float lum = sample_ground_luminance(ax, ay);
                    const bool light_bg = lum > 0.52f;
                    renderer.set_chunk_highlight(mk.chunk, 0.95f, light_bg ? 0.08f : 1.f, light_bg ? 0.08f : 1.f,
                                                 light_bg ? 0.08f : 1.f);
                }
            }
            }
            // Vista > Flechas 3D: place / hide the translucent arrows.
            {
                std::unordered_set<std::size_t> arrow3d_on;
                for (const auto& [key, kind] : want_arrow3d) {
                    const std::int32_t owner = static_cast<std::int32_t>(key >> 1);
                    const bool is_start = (key & 1) != 0;
                    const map::SplineInst* sp = nullptr;
                    for (const auto& s : edit_splines)
                        if (s.id == owner) {
                            sp = &s;
                            break;
                        }
                    if (!sp) continue;
                    const std::size_t ch = arrow3d_chunk(owner, is_start);
                    if (ch == static_cast<std::size_t>(-1)) continue;
                    const auto samp = spline::evaluate_spline(*sp, is_start ? 0.f : sp->length);
                    // ~2 % of the view, between 1.5 m and 40 m long; pulled back half its length at the
                    // start / out at the end so it straddles the node without hiding it
                    const float len = std::clamp(camera.radius * 0.03f, 1.5f, 40.f);
                    const float hx = std::sin(samp.heading_rad), hy = std::cos(samp.heading_rad);
                    const float off = is_start ? -0.15f * len : -0.85f * len;
                    const auto wt = store_world_transposed(arrow_world_matrix(
                        samp.x + hx * off, samp.y + hy * off, samp.z + 0.6f, samp.heading_rad, len));
                    renderer.set_chunk_world_matrix(ch, wt.data());
                    if (kind == 3) renderer.set_chunk_highlight(ch, 1.f, 1.f, 0.25f, 0.6f);
                    else if (kind == 2) renderer.set_chunk_highlight(ch, 1.f, 0.85f, 0.5f, 1.f);
                    else renderer.set_chunk_highlight(ch, 1.f, 0.3f, 0.85f, 1.f);
                    renderer.set_chunk_opacity(ch, kind >= 2 ? 0.7f : 0.5f);
                    renderer.set_chunk_visible(ch, true);
                    arrow3d_on.insert(ch);
                }
                for (const auto& [key, ch] : arrow3d_chunks)
                    if (!arrow3d_on.count(ch)) renderer.set_chunk_visible(ch, false);
            }
            // Path helpers: classic keeps surface_bias (original). Modern depth-tests (no always-on-top).
            // Hover / rule tint / pick only in Traffic Rules (or native SCO path editor).
            const bool in_traffic = (ev.tool == ui::EditorTool::TrafficRules);
            const bool tt_hover_tool = (ev.tool == ui::EditorTool::TracksTrips ||
                                        ev.tool == ui::EditorTool::StationLinks);
            if (!in_traffic && !sco_path_edit.active && !tt_hover_tool)
                hover_path_rail = -1; // never yellow-hover paths outside Traffic / Tracks / Stn links
            // OMSI: path helpers also visible while Tracks&Trips / StationLinks edit modes
            // (Unit121 modes 0x14/0x17/0x18 and stnlink range) so route membership is visible.
            extern int g_omsi_tt_mode;
            extern int g_omsi_sl_mode;
            // g_omsi_tt_mode is 0 by default, so it must NOT be tested on its own: that made the TT
            // colours (red/yellow members) show on every tab. Only the two TT tools count.
            const bool tt_path_vis =
                (panel.current_tool() == ui::EditorTool::StationLinks) ||
                (panel.current_tool() == ui::EditorTool::TracksTrips);
            const bool tt_paths_mode =
                (panel.current_tool() == ui::EditorTool::TracksTrips && g_omsi_tt_mode == 0) ||
                (panel.current_tool() == ui::EditorTool::StationLinks && g_omsi_sl_mode == 2);
            // Driving: the lanes' strips go away as the other helpers do; the switch in the Vista menu brings them back.
            static bool s_rails_drive = false, s_rails_hold = false, s_rails_was = false;
            if (bus_drive_active && !s_rails_drive) s_rails_hold = true, s_rails_was = show_path_rails;
            if (!bus_drive_active || show_path_rails != s_rails_was) s_rails_hold = false;
            s_rails_drive = bus_drive_active;
            const bool rails_vis =
                (autofill_path_mode || sco_path_edit.active ||
                 (!s_rails_hold && (in_traffic || show_path_rails || tt_path_vis))) &&
                edit_mode != EditMode::Mesh;
            static bool rails_were_vis = false;
            static std::uint64_t s_rails_sig = 0; // what the look of every rail depended on last frame (0: do them all)
            if (!rails_vis && rails_were_vis) {
                for (const auto& rail : path_rails) {
                    if (rail.alive) {
                        renderer.set_chunk_visible(rail.chunk, false);
                        renderer.set_chunk_highlight(rail.chunk, 0.f, 1.f, 1.f, 1.f);
                        renderer.set_chunk_wireframe(rail.chunk, false);
                    }
                }
            }
            rails_were_vis = rails_vis;
            if (!rails_vis) s_rails_sig = 0;
            if (rails_vis) {
            int sco_active_rail = selected_path_rail;
            if (sco_path_edit.active) {
                sco_active_rail = -1;
                const int ap = sco_path_edit.sel;
                if (ap >= 0) {
                    for (std::size_t ri = 0; ri < path_rails.size(); ++ri) {
                        const auto& rail = path_rails[ri];
                        if (rail.alive && rail.from_object && rail.owner_id == sco_path_edit.object_id &&
                            rail.path_index == ap) {
                            sco_active_rail = static_cast<int>(ri);
                            break;
                        }
                    }
                }
            }
            // Classic (path_style==0): textured helper + surface_bias. Rule colors MULTIPLY/lerp
            // the texture (amount ~0.55) so the helper_path bitmap stays visible.
            // Modern (path_style==1): same 3D rail mesh (GPU depth = free occlusion), solid
            // kKind / rule colors (amount 1). No 2D world overlay.
            const bool modern_paths = panel.imgui_state().path_style == 1;
            // Rebuild path-rail meshes when switching classic ↔ modern (width differs).
            {
                static int last_path_style = -1;
                const int cur_style = panel.imgui_state().path_style;
                if (last_path_style >= 0 && last_path_style != cur_style) {
                    path_rails_rebuild = true;
                    // Clear live rails so they are re-uploaded with the new strip width.
                    for (auto& rail : path_rails) {
                        if (!rail.alive) continue;
                        renderer.set_chunk_visible(rail.chunk, false);
                        path_rails_free_chunks.push_back(rail.chunk);
                        rail.alive = false;
                    }
                    path_rails.clear();
                    path_rails_kick_cpu();
                }
                last_path_style = cur_style;
            }
            // Modern base colors (distinct from rule tints: blues / black / turquoise / green / yellow).
            static const float kKindRGB[4][3] = {
                {0.72f, 0.28f, 0.95f}, // cars  → purple/magenta
                {0.55f, 0.95f, 0.35f}, // peds  → lime
                {0.95f, 0.35f, 0.70f}, // rail  → pink
                {0.20f, 0.95f, 0.75f}, // air   → mint
            };
            // Classic: multiply wash (shader col *= lerp(1,tint,amt)). amt < 0.99 keeps texture.
            constexpr float kClassicRuleAmt = 0.90f;
            constexpr float kClassicBlackAmt = 0.95f;
            constexpr float kClassicHoverAmt = 0.85f;
            poll_traffic_chain();
            {
                static int last_chain_hover = -1;
                static bool last_chain_ctrl = false;
                // Tracks & Trips: the anchor of the Ctrl-chain is always the selected (last clicked) track entry,
                // i.e. "path 1" of the route to complete, even when it was picked from the list or in another frame.
                if (tt_paths_mode && panel.current_tool() == ui::EditorTool::TracksTrips) {
                    auto& aman = omsi::tt::global_tt_man();
                    if (aman.loaded && aman.selected_track >= 0 &&
                        aman.selected_track < static_cast<int>(aman.data.tracks.size())) {
                        const auto& atr = aman.data.tracks[static_cast<std::size_t>(aman.selected_track)];
                        int ei = aman.selected_track_entry;
                        if (ei < 0 || ei >= static_cast<int>(atr.entries.size())) ei = static_cast<int>(atr.entries.size()) - 1;
                        int found = -1;
                        if (ei >= 0) {
                            const auto& ae = atr.entries[static_cast<std::size_t>(ei)];
                            // (looked for again only when the rail found last is not it any more; while its tile is
                            //  not loaded, when rails came or went and otherwise a few times a second)
                            static int s_anchor = -1;
                            static std::size_t s_anchor_n = 0;
                            static std::int32_t s_anchor_id = 0, s_anchor_pi = -1;
                            static std::uint32_t s_anchor_wait = 0;
                            auto is_anchor = [&](const PathRail& r) {
                                return r.alive && r.owner_id == ae.id && r.path_index == ae.path_index;
                            };
                            if (s_anchor >= 0 && static_cast<std::size_t>(s_anchor) < path_rails.size() &&
                                is_anchor(path_rails[static_cast<std::size_t>(s_anchor)])) {
                                found = s_anchor;
                            } else if (s_anchor >= 0 || s_anchor_n != path_rails.size() || s_anchor_id != ae.id ||
                                       s_anchor_pi != ae.path_index || ++s_anchor_wait >= 15u) {
                                for (std::size_t ri = 0; ri < path_rails.size(); ++ri)
                                    if (is_anchor(path_rails[ri])) { found = static_cast<int>(ri); break; }
                                s_anchor = found;
                                s_anchor_n = path_rails.size();
                                s_anchor_id = ae.id;
                                s_anchor_pi = ae.path_index;
                                s_anchor_wait = 0;
                            }
                        }
                        traffic_anchor_rail = found;
                    } else {
                        traffic_anchor_rail = -1;
                    }
                }
                const bool ctrl_chain = (in_traffic || tt_paths_mode) && ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
                if (ctrl_chain && traffic_anchor_rail >= 0 && hover_path_rail >= 0) {
                    if (hover_path_rail != last_chain_hover || !last_chain_ctrl)
                        kick_traffic_chain_async(traffic_anchor_rail, hover_path_rail);
                } else if (!ctrl_chain && last_chain_ctrl) {
                    traffic_chain_rails.clear();
                }
                last_chain_hover = hover_path_rail;
                last_chain_ctrl = ctrl_chain;
            }
            // TT / StnLink membership colors (Unit121 helper selected-byte +0x2dc):
            //   0 = clear (SelectAllHelper 0)
            //   1 = HovPath hover candidate
            //   2 = member of selected track / stnlink (all entries)
            //   3 = the selected trackentry / stnlinkentry
            // Applied only while TT modes or StationLinks tool are active — not in pure traffic.
            auto& tt_man = omsi::tt::global_tt_man();
            const bool tt_color_active = tt_path_vis && tt_man.loaded;
            // (The old Win32 file-list sync lived here; the ImGui combos now own the selection.)
            // Membership sets for O(1) lookup: (owner_id << 32) | path_index. [PERF] Kept from frame to frame and
            // filled again only when a hash over the entries says the track / link is another one or was edited
            // (they were built anew every frame: 1700 allocations for a 16 km track). Each rail keeps the answer
            // too, with the generation it is for, so a rail is looked up once - when it loads or the track changes.
            static std::unordered_set<std::uint64_t> tt_track_keys;
            std::uint64_t tt_sel_entry_key = 0;
            bool tt_have_sel_entry = false;
            static std::unordered_set<std::uint64_t> tt_stn_keys;
            static std::uint64_t s_tt_sig = 0;
            static std::uint32_t s_tt_gen = 0; // (0: nothing looked up yet)
            std::uint64_t tt_sel_stn_key = 0;
            bool tt_have_sel_stn = false;
            auto make_pk = [](std::int32_t oid, std::int32_t pi) -> std::uint64_t {
                return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(oid)) << 32) |
                       static_cast<std::uint32_t>(pi);
            };
            if (tt_color_active) {
                const omsi::tt::Track* sel_track = nullptr;
                const omsi::tt::StnLink* sel_link = nullptr;
                std::uint64_t sig = 1469598103934665603ull;
                auto mix_sig = [&sig](std::uint64_t v) { sig = (sig ^ v) * 1099511628211ull; };
                if (tt_man.selected_track >= 0 &&
                    tt_man.selected_track < static_cast<int>(tt_man.data.tracks.size())) {
                    sel_track = &tt_man.data.tracks[static_cast<std::size_t>(tt_man.selected_track)];
                    mix_sig(sel_track->entries.size() * 2u + 1u);
                    for (const auto& e : sel_track->entries) mix_sig(make_pk(e.id, e.path_index));
                    const int ei = tt_man.selected_track_entry;
                    if (ei >= 0 && ei < static_cast<int>(sel_track->entries.size())) {
                        const auto& e = sel_track->entries[static_cast<std::size_t>(ei)];
                        tt_sel_entry_key = make_pk(e.id, e.path_index);
                        tt_have_sel_entry = true;
                    }
                }
                if (panel.current_tool() == ui::EditorTool::StationLinks &&
                    tt_man.selected_stnlink >= 0 &&
                    tt_man.selected_stnlink < static_cast<int>(tt_man.data.stn_links.size())) {
                    sel_link = &tt_man.data.stn_links[static_cast<std::size_t>(tt_man.selected_stnlink)];
                    mix_sig(sel_link->entries.size() * 2u);
                    for (const auto& e : sel_link->entries) mix_sig(make_pk(e.id, e.path_index));
                    const int ei = tt_man.selected_stnlink_entry;
                    if (ei >= 0 && ei < static_cast<int>(sel_link->entries.size())) {
                        const auto& e = sel_link->entries[static_cast<std::size_t>(ei)];
                        tt_sel_stn_key = make_pk(e.id, e.path_index);
                        tt_have_sel_stn = true;
                    }
                }
                if (s_tt_gen == 0 || sig != s_tt_sig) {
                    s_tt_sig = sig;
                    if (++s_tt_gen == 0) s_tt_gen = 1;
                    tt_track_keys.clear();
                    tt_stn_keys.clear();
                    if (sel_track)
                        for (const auto& e : sel_track->entries) tt_track_keys.insert(make_pk(e.id, e.path_index));
                    if (sel_link)
                        for (const auto& e : sel_link->entries) tt_stn_keys.insert(make_pk(e.id, e.path_index));
                }
            }

            const bool traffic_paint = in_traffic || sco_path_edit.active;
            float br = 1.f, bg = 1.f, bb = 0.45f;
            const bool have_brush = traffic_paint && brush_preview_rgb(br, bg, bb);
            // (what the rule colours depend on besides the rules: the active brush)
            std::uint64_t tint_sig = 1469598103934665603ull;
            {
                const auto& brush = panel.imgui_path_rule_edit();
                auto mix_tint = [&tint_sig](std::uint64_t v) { tint_sig = (tint_sig ^ v) * 1099511628211ull; };
                auto float_bits = [](float f) {
                    std::uint32_t u = 0;
                    std::memcpy(&u, &f, sizeof u);
                    return static_cast<std::uint64_t>(u);
                };
                mix_tint(static_cast<std::uint32_t>(brush.traffic_brush));
                mix_tint((brush.crossed_out ? 1u : 0u) | (brush.has_speed ? 2u : 0u) | (brush.has_priority ? 4u : 0u) |
                         (brush.no_cars ? 8u : 0u) | (brush.buses ? 16u : 0u) | (brush.trucks ? 32u : 0u) |
                         (brush.no_overtake ? 64u : 0u));
                mix_tint(float_bits(brush.speed_kmh));
                mix_tint(float_bits(brush.priority));
                mix_tint(static_cast<std::uint32_t>(brush.density_uvg));
                mix_tint(static_cast<std::uint32_t>(panel.imgui_state().uvg_sel));
            }
            static std::vector<std::uint8_t> chain_mark; // (per rail: in the Ctrl-chain)
            const bool any_chain = !traffic_chain_rails.empty();
            if (any_chain) {
                chain_mark.assign(path_rails.size(), 0);
                for (const int ci : traffic_chain_rails)
                    if (ci >= 0 && static_cast<std::size_t>(ci) < chain_mark.size()) chain_mark[static_cast<std::size_t>(ci)] = 1;
            }
            follow_path_rail_centre();
            static std::uint32_t s_rail_turn = 0;
            ++s_rail_turn;
            // per rail: its chunk + 1 and the style last given (0 hidden, 1 classic, 2 modern)
            static std::vector<std::pair<std::size_t, int>> s_rail_style;
            s_rail_style.resize(path_rails.size());
            // Nothing they depend on changed: only the new rails and this frame's 32nd are worked out again.
            bool rails_steady = false;
            {
                std::uint64_t sig = tint_sig;
                auto mix = [&sig](std::uint64_t v) { sig = (sig ^ v) * 1099511628211ull; };
                auto bits = [](float f) {
                    std::uint32_t u = 0;
                    std::memcpy(&u, &f, sizeof u);
                    return static_cast<std::uint64_t>(u);
                };
                mix(path_rails.size());
                mix((modern_paths ? 1u : 0u) | (tt_color_active ? 2u : 0u) | (tt_paths_mode ? 4u : 0u) |
                    (tt_have_sel_entry ? 8u : 0u) | (tt_have_sel_stn ? 16u : 0u));
                mix(s_tt_gen);
                mix(tt_sel_entry_key);
                mix(tt_sel_stn_key);
                mix(static_cast<std::uint32_t>(hover_path_rail));
                mix(bits(path_rail_cx));
                mix(bits(path_rail_cy));
                mix(bits(editor_visual_radius_m));
                if (sig == 0) sig = 1;
                const bool simple = !traffic_paint && !any_chain && !sco_path_edit.active;
                if (junc.edit_obj != 0) sig = (sig ^ static_cast<std::uint64_t>(static_cast<std::uint32_t>(junc.edit_obj)) ^ (junc.edit_hidden.empty() ? 0ull : 1ull << 40)) * 1099511628211ull;
                rails_steady = simple && sig == s_rails_sig;
                s_rails_sig = simple ? sig : 0;
            }
            for (std::size_t ri = 0; ri < path_rails.size(); ++ri) {
                auto& rail = path_rails[ri];
                if (!rail.alive) continue;
                auto& style = s_rail_style[ri];
                if (style.first != rail.chunk + 1) style = {rail.chunk + 1, -1};
                // A 32nd of the rails each frame: where the owner is now, and its rule colour worked out again.
                const bool rail_turn = ((ri + s_rail_turn) & 31u) == 0;
                if (rails_steady && !rail_turn && style.second >= 0) continue;
                if (rail_turn) {
                    float ox = 0.f, oy = 0.f;
                    if (path_rail_owner_xy(rail.owner_id, rail.from_object, ox, oy)) {
                        rail.ox = ox;
                        rail.oy = oy;
                        rail.has_xy = true;
                    }
                    rail.tint_known = false;
                }
                const bool rail_sel = sco_path_edit.active && rail.from_object &&
                                      rail.owner_id == sco_path_edit.object_id &&
                                      sco_path_edit.is_selected(rail.path_index);
                const bool rail_hidden = sco_path_edit.active &&
                                         panel.imgui_state().sco_path_hide_visual &&
                                         rail.from_object && rail.owner_id == sco_path_edit.object_id &&
                                         !rail_sel;
                const bool rail_replaced = rail.from_object && junc.edit_obj != 0 && rail.owner_id == junc.edit_obj && !junc.edit_hidden.empty(); // (its preview has its own)
                const bool rail_show = !rail_hidden && !rail_replaced && path_rail_shown(rail);
                renderer.set_chunk_visible(rail.chunk, rail_show);
                if (!rail_show) {
                    renderer.set_chunk_highlight(rail.chunk, 0.f, 1.f, 1.f, 1.f);
                    if (rail_turn || style.second != 0) renderer.set_chunk_wireframe(rail.chunk, false);
                    style.second = 0;
                    continue;
                }
                // (off once hidden or shown again, or on its turn: thousands of rails each frame for a value that stays)
                const bool rail_style = rail_turn || style.second != (modern_paths ? 2 : 1);
                if (rail_style) {
                style.second = modern_paths ? 2 : 1;
                renderer.set_chunk_wireframe(rail.chunk, false);
                // classic: surface bias (its path.sli ribbon has its own height). Modern: the flat 6 cm strip
                // lay in the road's plane and sank / was cut by it; without the surface bias the renderer
                // draws it with the path-rail pipeline (vs_rail: +6 cm toward the eye, after the scene).
                renderer.set_chunk_render_phase(rail.chunk, omsi::gfx::dx12::WorldRenderPhase::Normal,
                                               /*surface_bias=*/!modern_paths, /*decal=*/false);
                }
                // (the rule colour is only looked at while painting traffic, or in the classic look: modern rails
                //  outside the traffic tool are drawn in their kind's colour - the rule scan per rail was wasted.
                //  Outside the traffic tool nobody edits rules: the rail's own copy serves until its turn above)
                std::array<float, 4> tint{1.f, 1.f, 1.f, 0.f};
                if (traffic_paint || (!modern_paths && (!rail.tint_known || rail.tint_sig != tint_sig))) {
                    tint = rail_tint_for(rail.from_object, rail.owner_id, rail.path_index, rail.path_typ);
                    std::copy(tint.begin(), tint.end(), rail.tint);
                    rail.tint_sig = tint_sig;
                    rail.tint_known = true;
                } else if (!modern_paths) {
                    std::copy(rail.tint, rail.tint + 4, tint.begin());
                }
                const bool chain_hit = any_chain && chain_mark[ri] != 0;
                const bool hovered = traffic_paint && (hover_path_rail == static_cast<int>(ri));
                const bool in_chain = traffic_paint && chain_hit;
                const int kk = (rail.path_typ >= 0 && rail.path_typ < 4) ? rail.path_typ : 0;
                const bool hover_or_chain = (hovered || in_chain) && have_brush;

                // TT membership (takes priority over neutral base, below traffic brush/hover)
                int tt_state = 0; // 0 none, 2 member, 3 selected entry
                if (tt_color_active) {
                    const auto pk = make_pk(rail.owner_id, rail.path_index);
                    if (rail.tt_gen != s_tt_gen) {
                        rail.tt_gen = s_tt_gen;
                        rail.tt_member = static_cast<std::uint8_t>((tt_track_keys.count(pk) ? 1u : 0u) |
                                                                   (tt_stn_keys.count(pk) ? 2u : 0u));
                    }
                    if (tt_have_sel_entry && pk == tt_sel_entry_key) tt_state = 3;
                    else if (rail.tt_member & 1u) tt_state = 2;
                    if (tt_have_sel_stn && pk == tt_sel_stn_key) tt_state = 3;
                    else if (tt_state == 0 && (rail.tt_member & 2u)) tt_state = 2;
                }

                const bool tt_hov = tt_color_active && tt_paths_mode &&
                                    (hover_path_rail == static_cast<int>(ri) || chain_hit);
                if (tt_hov) {
                    // Hover candidate (and the Ctrl-chain preview): yellow
                    renderer.set_chunk_highlight(rail.chunk, modern_paths ? 1.f : 0.92f, 1.0f, 0.9f, 0.0f);
                } else if (tt_state > 0 && !hover_or_chain && !(traffic_paint && tint[3] >= 0.01f)) {
                    // Exact RGB from Unit84 TSplineSegment_RenderSpline (selected:byte & 0xF):
                    //   1 hover:  R=0 G=0.5 B=1
                    //   2 member: R=1 G=0   B=0   (track/stnlink membership)
                    //   3 sel:    R=1 G=0.9 B=0   (0x3f666666 ≈ 0.9)
                    // Channel order confirmed: local_c=R, local_10=G, local_14=B
                    float tr, tg, tb, amt;
                    if (tt_state == 3) {
                        tr = 1.0f; tg = 0.30f; tb = 0.05f; // state 3 selected entry (bright red-orange)
                        amt = modern_paths ? 1.f : 0.92f;
                    } else {
                        // state 2 — same red for track members AND stnlink members
                        // (OMSI uses selected=2 for both tracks and stnlink path segments)
                        tr = 0.85f; tg = 0.02f; tb = 0.02f; // members: red
                        amt = modern_paths ? 1.f : 0.88f;
                    }
                    renderer.set_chunk_highlight(rail.chunk, amt, tr, tg, tb);
                } else if (modern_paths) {
                    if (hover_or_chain)
                        renderer.set_chunk_highlight(rail.chunk, 1.f, br, bg, bb);
                    else if (traffic_paint && tint[3] >= 0.01f)
                        renderer.set_chunk_highlight(rail.chunk, 1.f, tint[0], tint[1], tint[2]);
                    else
                        renderer.set_chunk_highlight(rail.chunk, 1.f, kKindRGB[kk][0], kKindRGB[kk][1],
                                                    kKindRGB[kk][2]);
                } else {
                    if (!traffic_paint && tt_state == 0) {
                        // white unless the path has rules (then its rule colour)
                        if (tint[3] >= 0.01f)
                            renderer.set_chunk_highlight(rail.chunk, kClassicRuleAmt, tint[0], tint[1], tint[2]);
                        else
                            renderer.set_chunk_highlight(rail.chunk, 1.f, 1.f, 1.f, 1.f);
                    } else if (hover_or_chain) {
                        renderer.set_chunk_highlight(rail.chunk, kClassicHoverAmt, br, bg, bb);
                    } else if (tint[3] >= 0.01f) {
                        const float lum = 0.2126f * tint[0] + 0.7152f * tint[1] + 0.0722f * tint[2];
                        const float amt = (lum < 0.12f) ? kClassicBlackAmt : kClassicRuleAmt;
                        renderer.set_chunk_highlight(rail.chunk, amt, tint[0], tint[1], tint[2]);
                    } else {
                        renderer.set_chunk_highlight(rail.chunk, 1.f, 1.f, 1.f, 1.f); // no rules: white
                    }
                }
                (void)rail_sel;
                (void)sco_active_rail;
            }
            // Modern endpoint NODES as 3D spheres (same depth/surface_bias as rails — not 2D overlay).
            if (modern_paths && rails_vis) {
                static std::vector<std::size_t> modern_node_chunks;
                static bool node_pool_init = false;
                if (!node_pool_init && !path_mark_verts.empty()) {
                    constexpr int kPool = 256;
                    modern_node_chunks.reserve(static_cast<std::size_t>(kPool));
                    for (int i = 0; i < kPool; ++i) {
                        if (!renderer.append_textured_mesh(
                                path_mark_verts.data(), static_cast<std::uint32_t>(path_mark_verts.size()),
                                path_mark_inds.data(), static_cast<std::uint32_t>(path_mark_inds.size()), {},
                                0u))
                            break;
                        const std::size_t ch = renderer.chunk_count() - 1;
                        renderer.set_chunk_visible(ch, false);
                        renderer.set_chunk_fixed_lit(ch, true);
                        // over the ground like the modern rails (path-rail pipeline), never half buried
                        renderer.set_chunk_path_rail(ch, true);
                        renderer.set_chunk_render_phase(ch, omsi::gfx::dx12::WorldRenderPhase::Normal,
                                                       /*surface_bias=*/false, /*decal=*/false);
                        modern_node_chunks.push_back(ch);
                    }
                    node_pool_init = true;
                }
                for (std::size_t ch : modern_node_chunks)
                    renderer.set_chunk_visible(ch, false);
                std::size_t ni = 0;
                auto place_node = [&](float x, float y, float z, float r, float g, float b, bool start) {
                    if (ni >= modern_node_chunks.size()) return;
                    const std::size_t ch = modern_node_chunks[ni++];
                    const float sc = start ? 0.11f : 0.09f;
                    const XMMATRIX world =
                        DirectX::XMMatrixMultiply(DirectX::XMMatrixScaling(sc, sc, sc),
                                                 DirectX::XMMatrixTranslation(x, y, z + 0.04f));
                    const auto wt = store_world_transposed(world);
                    renderer.set_chunk_world_matrix(ch, wt.data());
                    renderer.set_chunk_highlight(ch, 1.f, r, g, b);
                    renderer.set_chunk_visible(ch, true);
                };
                for (std::size_t ri = 0; ri < path_rails.size(); ++ri) {
                    // (no sphere left: the ends and rule colours of the other thousands of rails were for nothing)
                    if (ni >= modern_node_chunks.size()) break;
                    const auto& rail = path_rails[ri];
                    if (!rail.alive) continue;
                    if (!path_rail_shown(rail)) continue;
                    float sx, sy, sz, ex, ey, ez;
                    if (!path_rail_endpoints(static_cast<int>(ri), sx, sy, sz, ex, ey, ez)) continue;
                    const auto tint =
                        rail_tint_for(rail.from_object, rail.owner_id, rail.path_index, rail.path_typ);
                    const int kk = (rail.path_typ >= 0 && rail.path_typ < 4) ? rail.path_typ : 0;
                    float cr = kKindRGB[kk][0], cg = kKindRGB[kk][1], cb = kKindRGB[kk][2];
                    if (in_traffic && tint[3] >= 0.01f) {
                        cr = tint[0];
                        cg = tint[1];
                        cb = tint[2];
                    }
                    float br, bg, bb;
                    if (in_traffic && (hover_path_rail == static_cast<int>(ri) ||
                                      rail_in_traffic_chain(static_cast<int>(ri))) &&
                        brush_preview_rgb(br, bg, bb)) {
                        cr = br;
                        cg = bg;
                        cb = bb;
                    }
                    place_node(sx, sy, sz, cr, cg, cb, true);
                    place_node(ex, ey, ez, cr, cg, cb, false);
                }
            }
            }
            // Traffic rules inspector (bottom-right): hover or Alt-selected path.
            if (in_traffic) {
                const int panel_rail =
                    (selected_path_rail >= 0 && (GetAsyncKeyState(VK_MENU) & 0x8000) == 0 &&
                     hover_path_rail < 0)
                        ? selected_path_rail
                        : (hover_path_rail >= 0 ? hover_path_rail
                                               : (selected_path_rail >= 0 ? selected_path_rail : -1));
                // Prefer live hover; keep sticky selection when not hovering.
                const int show_rail = (hover_path_rail >= 0) ? hover_path_rail : selected_path_rail;
                if (show_rail >= 0 && static_cast<std::size_t>(show_rail) < path_rails.size()) {
                    const auto& pr = path_rails[static_cast<std::size_t>(show_rail)];
                    if (pr.alive) {
                        auto* rules = path_rules_for(pr.from_object, pr.owner_id);
                        ImGui::SetNextWindowPos(
                            ImVec2(ImGui::GetIO().DisplaySize.x - 12.f, ImGui::GetIO().DisplaySize.y - 12.f),
                            ImGuiCond_Always, ImVec2(1.f, 1.f));
                        ImGui::SetNextWindowSize(ImVec2(340.f, 0.f), ImGuiCond_Always);
                        ImGui::SetNextWindowBgAlpha(0.92f);
                        if (ImGui::Begin("##path_rules_hover", nullptr,
                                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                             ImGuiWindowFlags_AlwaysAutoResize |
                                             ImGuiWindowFlags_NoFocusOnAppearing |
                                             ImGuiWindowFlags_NoNav)) {
                            ImGui::Text("path id: %d, %s id: %d", pr.path_index,
                                        pr.from_object ? ".sco" : ".sli", pr.owner_id);
                            ImGui::Separator();
                            if (!rules) {
                                ImGui::TextDisabled(omsi::ui::i18n::tr_lit("(sin rules)"));
                            } else {
                                // Collect indices for this path_index only
                                std::vector<std::size_t> idxs;
                                for (std::size_t i = 0; i < rules->size(); ++i)
                                    if ((*rules)[i].path_index == pr.path_index) idxs.push_back(i);
                                int remove_i = -1;
                                for (std::size_t n = 0; n < idxs.size(); ++n) {
                                    const std::size_t ri = idxs[n];
                                    auto& r = (*rules)[ri];
                                    ImGui::PushID(static_cast<int>(ri));
                                    // Drag handle
                                    ImGui::Selectable("::", false, ImGuiSelectableFlags_None,
                                                      ImVec2(18.f, 0.f));
                                    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                                        ImGui::SetDragDropPayload("PATH_RULE_ORD", &ri, sizeof(ri));
                                        ImGui::Text("%s", r.keyword.c_str());
                                        ImGui::EndDragDropSource();
                                    }
                                    if (ImGui::BeginDragDropTarget()) {
                                        if (const ImGuiPayload* pl =
                                                ImGui::AcceptDragDropPayload("PATH_RULE_ORD")) {
                                            const std::size_t from =
                                                *static_cast<const std::size_t*>(pl->Data);
                                            if (from != ri && from < rules->size()) {
                                                auto tmp = (*rules)[from];
                                                rules->erase(rules->begin() +
                                                             static_cast<std::ptrdiff_t>(from));
                                                const std::size_t to =
                                                    (from < ri) ? (ri - 1) : ri;
                                                rules->insert(rules->begin() +
                                                                  static_cast<std::ptrdiff_t>(to),
                                                              std::move(tmp));
                                                if (pr.from_object) {
                                                    for (const auto& o : edit_objects)
                                                        if (o.id == pr.owner_id) {
                                                            persist_editor_xy(o.position.x, o.position.y);
                                                            break;
                                                        }
                                                } else {
                                                    for (const auto& s : edit_splines)
                                                        if (s.id == pr.owner_id) {
                                                            persist_editor_xy(s.position.x, s.position.y);
                                                            break;
                                                        }
                                                }
                                            }
                                        }
                                        ImGui::EndDragDropTarget();
                                    }
                                    ImGui::SameLine();
                                    // UVG group index + name (unsched_vehgroups.txt order = OMSI TPathRule density arrays)
                                    {
                                        const auto& uvg = panel.imgui_state().uvg_groups;
                                        char gbuf[96];
                                        if (rule_ieq(r.keyword, "trafficdensity") &&
                                            r.extra >= 0 && static_cast<std::size_t>(r.extra) < uvg.size())
                                            std::snprintf(gbuf, sizeof(gbuf), "(%d) %s", r.extra,
                                                          uvg[static_cast<std::size_t>(r.extra)].c_str());
                                        else
                                            std::snprintf(gbuf, sizeof(gbuf), "(%d)", r.extra);
                                        ImGui::TextUnformatted(gbuf);
                                    }
                                    ImGui::SameLine();
                                    // Label (Spanish + value) — matches OMSI SetRule keywords
                                    const char* label = r.keyword.c_str();
                                    char buf[128];
                                    if (rule_ieq(r.keyword, "trafficdensity")) {
                                        if (r.kill || r.value <= 1.e-4f)
                                            std::snprintf(buf, sizeof(buf), "no_programado");
                                        else
                                            std::snprintf(buf, sizeof(buf), "densidad %.3g", r.value);
                                        label = buf;
                                    } else if (rule_ieq(r.keyword, "overtaking_prohib"))
                                        label = "no_adelantar";
                                    else if (rule_ieq(r.keyword, "no_cars"))
                                        label = "no_autos";
                                    else if (rule_ieq(r.keyword, "speedlimit")) {
                                        std::snprintf(buf, sizeof(buf), "velocidad %.0f", r.value);
                                        label = buf;
                                    } else if (rule_ieq(r.keyword, "priority")) {
                                        std::snprintf(buf, sizeof(buf), "prioridad %.0f", r.value);
                                        label = buf;
                                    } else if (rule_ieq(r.keyword, "buses"))
                                        label = "buses";
                                    else if (rule_ieq(r.keyword, "trucks"))
                                        label = "trucks";
                                    ImGui::TextUnformatted(label);
                                    // Edit speed (pencil) — only for speedlimit
                                    if (rule_ieq(r.keyword, "speedlimit") && !r.kill) {
                                        ImGui::SameLine();
                                        if (ImGui::SmallButton("e")) {
                                            ImGui::OpenPopup("edit_speed");
                                        }
                                        if (ImGui::BeginPopup("edit_speed")) {
                                            ImGui::SetNextItemWidth(100.f);
                                            float sp = r.value;
                                            if (ImGui::InputFloat("km/h", &sp, 5.f, 10.f, "%.0f")) {
                                                if (sp < 0.f) sp = 0.f;
                                                if (sp > 200.f) sp = 200.f;
                                                r.value = sp;
                                                if (pr.from_object) {
                                                    for (const auto& o : edit_objects)
                                                        if (o.id == pr.owner_id) {
                                                            persist_editor_xy(o.position.x, o.position.y);
                                                            break;
                                                        }
                                                } else {
                                                    for (const auto& s : edit_splines)
                                                        if (s.id == pr.owner_id) {
                                                            persist_editor_xy(s.position.x, s.position.y);
                                                            break;
                                                        }
                                                }
                                            }
                                            ImGui::EndPopup();
                                        }
                                    }
                                    // Delete
                                    ImGui::SameLine();
                                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.15f, 0.15f, 0.9f));
                                    if (ImGui::SmallButton("x")) remove_i = static_cast<int>(ri);
                                    ImGui::PopStyleColor();
                                    ImGui::PopID();
                                }
                                if (remove_i >= 0 && static_cast<std::size_t>(remove_i) < rules->size()) {
                                    rules->erase(rules->begin() + remove_i);
                                    if (pr.from_object) {
                                        for (const auto& o : edit_objects)
                                            if (o.id == pr.owner_id) {
                                                persist_editor_xy(o.position.x, o.position.y);
                                                break;
                                            }
                                    } else {
                                        for (const auto& s : edit_splines)
                                            if (s.id == pr.owner_id) {
                                                persist_editor_xy(s.position.x, s.position.y);
                                                break;
                                            }
                                    }
                                    for (auto& rail : path_rails) {
                                        if (!rail.alive) continue;
                                        if (rail.owner_id == pr.owner_id &&
                                            rail.from_object == pr.from_object &&
                                            rail.path_index == pr.path_index)
                                            tint_path_rail_chunk(rail);
                                    }
                                }
                            }
                            ImGui::TextDisabled(omsi::ui::i18n::tr_lit("Alt+click = seleccionar | Shift = borrar brush"));
                        }
                        ImGui::End();
                    }
                }
            }
            for (const auto& e : entry_chunks)
                if (e.visible) renderer.set_chunk_highlight(e.chunk, kSelAmt, kSelR, kSelG, kSelB);
            if (autofill_hover_marker >= 0) {
                const auto& mk = end_markers[static_cast<std::size_t>(autofill_hover_marker)];
                renderer.set_chunk_highlight(mk.chunk, 1.f, 0.25f, 1.f, 0.35f); // magenta finger target
            }
            if (autofill_hover_path_marker >= 0) {
                const auto& mk = end_markers[static_cast<std::size_t>(autofill_hover_path_marker)];
                renderer.set_chunk_highlight(mk.chunk, 1.f, 0.35f, 1.f, 0.55f); // cyan path target
            }
            if (path_align_hover_marker >= 0 && edit_mode == EditMode::Grab) {
                const auto& mk = end_markers[static_cast<std::size_t>(path_align_hover_marker)];
                renderer.set_chunk_highlight(mk.chunk, 0.2f, 1.f, 0.45f, 0.4f);
            }
            if (ev.tool == ui::EditorTool::Tile) {
                const auto tile_t0 = std::chrono::steady_clock::now();
                rebuild_neighbor_wireframes();
                const auto cam_tile = centerkachel_as_active();
                std::int32_t hover_gx = -1;
                std::int32_t hover_gy = -1;
                if (!over_ui && !bus_drive_active) {
                    float tmx = 0.f, tmy = 0.f, tfw = 1.f, tfh = 1.f;
                    input::cursor_to_framebuffer(window, tmx, tmy, tfw, tfh);
                    if (const auto hit = camera.hit_ground_xy(tmx, tmy, tfw, tfh)) {
                        const auto [wx, wy] = editor_to_world_xy(hit->x, hit->y);
                        const auto hover_ck =
                            map::centerkachel_from_world(cfg.global, world.tile_layout(), wx, wy);
                        if (hover_ck.valid) {
                            hover_gx = hover_ck.gx;
                            hover_gy = hover_ck.gy;
                        }
                    }
                }
                constexpr float kEmptyFrameAmt = 0.18f;
                for (const auto& slot : tile_frame_empty_pool) {
                    if (slot.chunk == static_cast<std::size_t>(-1)) continue;
                    const bool is_cam =
                        cam_tile.resolved && slot.tile_gx == cam_tile.grid_x && slot.tile_gy == cam_tile.grid_y;
                    const bool is_hover = slot.tile_gx == hover_gx && slot.tile_gy == hover_gy;
                    if (is_cam || is_hover) continue;
                    renderer.set_chunk_wireframe(slot.chunk, true);
                    renderer.set_chunk_visible(slot.chunk, true);
                    renderer.set_chunk_highlight(slot.chunk, kEmptyFrameAmt, 0.42f, 0.48f, 0.55f);
                }
                const bool hover_is_cam =
                    hover_gx == cam_tile.grid_x && hover_gy == cam_tile.grid_y;
                if (cam_tile.resolved) {
                    if (hover_is_cam)
                        set_tile_cell_highlight(cam_tile.grid_x, cam_tile.grid_y, 0.45f, 1.f, 0.95f, 0.55f);
                    else
                        set_tile_cell_highlight(cam_tile.grid_x, cam_tile.grid_y, 0.30f, 0.15f, 0.85f, 0.45f);
                }
                if (hover_gx >= 0 && hover_gy >= 0 && !hover_is_cam)
                    set_tile_cell_highlight(hover_gx, hover_gy, kHoverAmt, kHoverR, kHoverG, kHoverB);
                if (tile_dbg.enabled) {
                    ++tile_dbg.tile_tab_frames;
                    tile_dbg.tile_tab_ns += std::chrono::steady_clock::now() - tile_t0;
                    const auto now = std::chrono::steady_clock::now();
                    if (now - tile_dbg.last_report >= std::chrono::seconds(1)) {
                        const double avg_ms =
                            tile_dbg.tile_tab_frames > 0
                                ? std::chrono::duration<double, std::milli>(tile_dbg.tile_tab_ns).count() /
                                      static_cast<double>(tile_dbg.tile_tab_frames)
                                : 0.0;
                        log::info("TILE_DEBUG summary frames=" + std::to_string(tile_dbg.tile_tab_frames) +
                                  " avg_tile_tab_ms=" + std::to_string(avg_ms) + " wf_rebuilds=" +
                                  std::to_string(tile_dbg.wireframe_rebuilds) + " wf_fail=" +
                                  std::to_string(tile_dbg.wireframe_upsert_fail) + " wf_pool=" +
                                  std::to_string(tile_frame_empty_pool.size()) + " center=(" +
                                  std::to_string(centerkachel.gx) + "," + std::to_string(centerkachel.gy) + ")" +
                                  " valid=" + std::to_string(centerkachel.valid));
                        tile_dbg.tile_tab_frames = 0;
                        tile_dbg.tile_tab_ns = {};
                        tile_dbg.last_report = now;
                    }
                }
            } else {
                hide_tile_frame_slots();
            }
            if (edit_mode != EditMode::AttachPickSpline && hover_object >= 0 && object_tab_highlight) {
                if (const auto ei =
                        spline_attach_entry_for_object(edit_objects[static_cast<std::size_t>(hover_object)].id)) {
                    highlight_spline_attach_group(*ei, kHoverAmt, kHoverR, kHoverG, kHoverB);
                    highlight_spline_next_chain(edit_spline_attachments[*ei].parent_spline_id, 0.5f, 0.2f, 0.95f,
                                                1.f);
                    if (parked_hot_hook)
                        for (const auto goid : spline_attach_group_object_ids(*ei))
                            parked_hot_hook(goid, kHoverAmt, kHoverR, kHoverG, kHoverB);
                } else {
                    const auto oid = edit_objects[static_cast<std::size_t>(hover_object)].id;
                    for (const auto& sp : scene_places) {
                        if (sp.alive && sp.object_id == oid)
                            renderer.set_chunk_highlight(sp.chunk, kHoverAmt, kHoverR, kHoverG, kHoverB);
                    }
                    if (parked_hot_hook) parked_hot_hook(oid, kHoverAmt, kHoverR, kHoverG, kHoverB);
                }
            }
            if (ev.tool == ui::EditorTool::TracksTrips || ev.tool == ui::EditorTool::StationLinks) {
                // Stations: stops of the selected trip / links in red, hovered busstop in yellow,
                // clicked busstop in bright red.
                auto& ttm = omsi::tt::global_tt_man();
                // [PERF] (noted here, painted together below: every stop went over all the places of the map, every frame)
                struct StopPaint {
                    std::int32_t oid;
                    float amt, r, g, b;
                };
                static std::vector<StopPaint> stop_paint;
                stop_paint.clear();
                auto paint_obj = [&](std::int32_t oid, float amt, float r, float g, float b) {
                    stop_paint.push_back(StopPaint{oid, amt, r, g, b});
                };
                if (ev.tool == ui::EditorTool::TracksTrips && ttm.loaded && ttm.selected_trip >= 0 &&
                    ttm.selected_trip < static_cast<int>(ttm.data.trips.size())) {
                    const auto& tp = ttm.data.trips[static_cast<std::size_t>(ttm.selected_trip)];
                    for (const auto& st : tp.stations) paint_obj(st.object_id, 0.85f, 0.85f, 0.02f, 0.02f);
                }
                if (ev.tool == ui::EditorTool::StationLinks && ttm.loaded && ttm.selected_stnlink >= 0 &&
                    ttm.selected_stnlink < static_cast<int>(ttm.data.stn_links.size())) {
                    const auto& L = ttm.data.stn_links[static_cast<std::size_t>(ttm.selected_stnlink)];
                    if (L.from_id) paint_obj(L.from_id, 0.85f, 0.85f, 0.02f, 0.02f);
                    if (L.to_id) paint_obj(L.to_id, 0.85f, 0.85f, 0.02f, 0.02f);
                }
                if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                    const auto* sm = rail_sco_get(edit_objects[static_cast<std::size_t>(selected_object)].sco_path, true);
                    if (sm && sm->special == sco::ScoSpecial::Busstop)
                        paint_obj(edit_objects[static_cast<std::size_t>(selected_object)].id, 0.95f, 1.f, 0.05f, 0.05f);
                }
                if (hover_object >= 0 && static_cast<std::size_t>(hover_object) < edit_objects.size())
                    paint_obj(edit_objects[static_cast<std::size_t>(hover_object)].id, 0.92f, 1.f, 0.9f, 0.f);
                if (!stop_paint.empty()) {
                    // The places of the objects asked for (object id, index in scene_places), by id. One walk over the
                    // map's places, when the stops or the number of places change and otherwise every 15 frames (a
                    // place that went to another object); each entry is checked again before it is painted.
                    static std::vector<std::pair<std::int32_t, std::size_t>> stop_places;
                    static std::vector<std::int32_t> stop_ids;
                    static std::uint64_t stop_sig = 0;
                    static std::uint32_t stop_age = 0;
                    std::uint64_t sig = 1469598103934665603ull ^ scene_places.size();
                    for (const auto& p : stop_paint)
                        sig = (sig ^ static_cast<std::uint32_t>(p.oid)) * 1099511628211ull;
                    if (sig != stop_sig || ++stop_age >= 15u) {
                        stop_sig = sig;
                        stop_age = 0;
                        stop_ids.clear();
                        for (const auto& p : stop_paint) stop_ids.push_back(p.oid);
                        std::sort(stop_ids.begin(), stop_ids.end());
                        stop_ids.erase(std::unique(stop_ids.begin(), stop_ids.end()), stop_ids.end());
                        stop_places.clear();
                        for (std::size_t pi = 0; pi < scene_places.size(); ++pi) {
                            const auto& sp = scene_places[pi];
                            if (sp.alive && std::binary_search(stop_ids.begin(), stop_ids.end(), sp.object_id))
                                stop_places.emplace_back(sp.object_id, pi);
                        }
                        std::sort(stop_places.begin(), stop_places.end());
                    }
                    for (const auto& p : stop_paint) { // (in this order: the later colour wins)
                        auto it = std::lower_bound(stop_places.begin(), stop_places.end(),
                                                   std::pair<std::int32_t, std::size_t>(p.oid, std::size_t{0}));
                        for (; it != stop_places.end() && it->first == p.oid; ++it) {
                            if (it->second >= scene_places.size()) continue;
                            const auto& sp = scene_places[it->second];
                            if (sp.alive && sp.object_id == p.oid)
                                renderer.set_chunk_highlight(sp.chunk, p.amt, p.r, p.g, p.b);
                        }
                    }
                }
            }
            if ((edit_mode == EditMode::AttachPickSpline || ev.tool == ui::EditorTool::Spline ||
                 sco_path_edit.active) &&
                hover_spline >= 0 && static_cast<std::size_t>(hover_spline) < edit_splines.size()) {
                if (auto* gpu = find_spline_gpu(edit_splines[static_cast<std::size_t>(hover_spline)].id))
                    highlight_chunks(gpu->chunks, kHoverAmt, kHoverR, kHoverG, kHoverB);
            }
            if (object_tab_highlight && selected_object >= 0 &&
                static_cast<std::size_t>(selected_object) < edit_objects.size() &&
                !sco_path_edit.active && edit_mode != EditMode::Mesh) {
                if (const auto ei = spline_attach_entry_for_object(
                        edit_objects[static_cast<std::size_t>(selected_object)].id)) {
                    highlight_spline_attach_group(*ei, kSelAmt, kSelR, kSelG, kSelB);
                    highlight_spline_next_chain(edit_spline_attachments[*ei].parent_spline_id, 0.55f, 0.15f, 0.9f,
                                                1.f);
                    if (parked_hot_hook)
                        for (const auto goid : spline_attach_group_object_ids(*ei))
                            parked_hot_hook(goid, kSelAmt, kSelR, kSelG, kSelB);
                } else {
                    const auto oid = edit_objects[static_cast<std::size_t>(selected_object)].id;
                    for (const auto& sp : scene_places) {
                        if (sp.alive && sp.object_id == oid)
                            renderer.set_chunk_highlight(sp.chunk, kSelAmt, kSelR, kSelG, kSelB);
                    }
                    if (parked_hot_hook) parked_hot_hook(oid, kSelAmt, kSelR, kSelG, kSelB);
                }
            }
            if (spline_tab_highlight && selected_spline >= 0 &&
                static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                const std::int32_t sid = edit_splines[static_cast<std::size_t>(selected_spline)].id;
                if (auto* gpu = find_spline_gpu(sid))
                    highlight_chunks(gpu->chunks, kSelAmt, kSelR, kSelG, kSelB);
                for (std::size_t ei = 0; ei < edit_spline_attachments.size(); ++ei) {
                    if (edit_spline_attachments[ei].parent_spline_id != sid) continue;
                    highlight_spline_attach_group(ei, 0.4f, 1.f, 0.55f, 0.15f);
                }
            }
            if (object_tab_highlight && !sco_path_edit.active && edit_mode != EditMode::Mesh) {
                // (one walk over the places for the whole group, not one for each of its objects: 500 of them on a big map
                //  were millions of looks a picture)
                static std::vector<std::int32_t> s_group_ids;
                s_group_ids.clear();
                for (int gi : group_sel_obj) {
                    if (gi < 0 || static_cast<std::size_t>(gi) >= edit_objects.size()) continue;
                    s_group_ids.push_back(edit_objects[static_cast<std::size_t>(gi)].id);
                    if (parked_hot_hook) parked_hot_hook(s_group_ids.back(), kSelAmt, kSelR, kSelG, kSelB);
                }
                if (!s_group_ids.empty()) {
                    std::sort(s_group_ids.begin(), s_group_ids.end());
                    for (const auto& sp : scene_places)
                        if (sp.alive && std::binary_search(s_group_ids.begin(), s_group_ids.end(), sp.object_id))
                            renderer.set_chunk_highlight(sp.chunk, kSelAmt, kSelR, kSelG, kSelB);
                }
            }
            if (spline_tab_highlight) {
                for (int gi : group_sel_spl) {
                    if (gi < 0 || static_cast<std::size_t>(gi) >= edit_splines.size()) continue;
                    if (auto* g = find_spline_gpu(edit_splines[static_cast<std::size_t>(gi)].id))
                        highlight_chunks(g->chunks, kSelAmt, kSelR, kSelG, kSelB);
                }
            }
            // Live red tint while dragging Recuadro/Lazo (circle already mutates group_sel).
            if (kMeshTintHighlight && marquee.phase == MarqueePhase::Select && marquee.dragging &&
                sel_shape != SelShapeMode::Circle && !over_ui) {
                float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
                input::cursor_to_framebuffer(window, mx, my, fw, fh);
                const float aspect = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                float wvp_live[16]{};
                camera.build_world_view_proj(aspect, wvp_live);
                const float minx = (std::min)(marquee.sx0, marquee.sx1);
                const float maxx = (std::max)(marquee.sx0, marquee.sx1);
                const float miny = (std::min)(marquee.sy0, marquee.sy1);
                const float maxy = (std::max)(marquee.sy0, marquee.sy1);
                auto point_in_lasso = [&](float sx, float sy) -> bool {
                    if (sel_lasso_pts.size() < 3) return false;
                    bool inside = false;
                    for (std::size_t i = 0, j = sel_lasso_pts.size() - 1; i < sel_lasso_pts.size(); j = i++) {
                        const float yi = sel_lasso_pts[i].y, yj = sel_lasso_pts[j].y;
                        const float xi = sel_lasso_pts[i].x, xj = sel_lasso_pts[j].x;
                        if (((yi > sy) != (yj > sy)) &&
                            (sx < (xj - xi) * (sy - yi) / ((yj - yi) + 1.e-8f) + xi))
                            inside = !inside;
                    }
                    return inside;
                };
                auto in_preview = [&](float sx, float sy) {
                    if (sel_shape == SelShapeMode::Lasso) return point_in_lasso(sx, sy);
                    return sx >= minx && sx <= maxx && sy >= miny && sy <= maxy;
                };
                for (const auto& sp : scene_places) {
                    if (!sp.alive) continue;
                    float sx = 0.f, sy = 0.f;
                    if (!world_to_screen(sp.tx, sp.ty, sp.tz, 0.f, 0.f, fw, fh, wvp_live, sx, sy)) continue;
                    if (!in_preview(sx, sy)) continue;
                    renderer.set_chunk_highlight(sp.chunk, kSelAmt, kSelR, kSelG, kSelB);
                }
                for (std::size_t i = 0; i < edit_splines.size(); ++i) {
                    const auto& s = edit_splines[i];
                    const auto samp = spline::evaluate_spline(s, s.length * 0.5f);
                    float sx = 0.f, sy = 0.f;
                    if (!world_to_screen(samp.x, samp.y, samp.z, 0.f, 0.f, fw, fh, wvp_live, sx, sy)) continue;
                    if (!in_preview(sx, sy)) continue;
                    if (auto* g = find_spline_gpu(s.id)) highlight_chunks(g->chunks, kSelAmt, kSelR, kSelG, kSelB);
                }
            }
            // Circle: hover preview of exactly what a click / stroke takes (red when Ctrl/Shift removes)
            if (marquee.phase == MarqueePhase::Select && sel_shape == SelShapeMode::Circle && !over_ui &&
                edit_mode == EditMode::None) {
                float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
                input::cursor_to_framebuffer(window, mx, my, fw, fh);
                const float aspect = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                float wvp_c[16]{};
                camera.build_world_view_proj(aspect, wvp_c);
                static std::vector<int> s_ch_o, s_ch_s;
                static std::vector<std::size_t> s_ch_p;
                circle_hits(mx, my, fw, fh, wvp_c, s_ch_o, s_ch_s, &s_ch_p);
                const bool rem = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0 || (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                const float hr = rem ? 1.f : 0.55f, hg = rem ? 0.3f : 0.95f, hb = rem ? 0.25f : 1.f;
                for (const std::size_t pi : s_ch_p)
                    if (pi < scene_places.size()) renderer.set_chunk_highlight(scene_places[pi].chunk, 0.5f, hr, hg, hb);
                for (const int si : s_ch_s)
                    if (si >= 0 && static_cast<std::size_t>(si) < edit_splines.size())
                        if (auto* g = find_spline_gpu(edit_splines[static_cast<std::size_t>(si)].id))
                            highlight_chunks(g->chunks, 0.5f, hr, hg, hb);
            }
            {
                const auto& hid_o = panel.imgui_state().hidden_object_ids;
                const auto& hid_s = panel.imgui_state().hidden_spline_ids;
                const float op = panel.imgui_state().mesh_opacity;
                const bool ghost = op < 0.995f;
                // Always restore visible+opacity when not intentionally hidden. Previously only
                // wrote when ghost/hide was true, so a lowered opacity or a stream hide could leave
                // splines transparent/invisible until a click remeshed them.
                {
                    auto _watch = main_watchdog.phase("sco_visibility");
                    auto _perf = frame_profiler.scope(MapEditorFrameProfiler::ScoVisibility);
                    if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: pre_sco_visibility");
                    // Apply script-driven visibility exactly once, after UI/input events, then let
                    // explicit editor hiding and distance culling override it below.
                    // Traffic-light / script visibility only needs ~30 Hz, not every frame; it
                    // iterates every alive place (2+ ms on large maps). Run every 4th frame.
                    static int s_sco_vis_tick = 0;
                    static double s_sco_vis_t = 0.0;
                    // (while tiles stream in, a few times a second: never, the lights froze for as long as it lasted)
                    const bool sco_vis_tick = ++s_sco_vis_tick >= 4 && glfwGetTime() - s_sco_vis_t >= (stream_busy() ? 0.25 : 0.032 * keep_now.scripts_slower);
                    if (sco_vis_tick) {
                        s_sco_vis_tick = 0;
                        s_sco_vis_t = glfwGetTime();
                    }
                    try {
                        if (g_editor_frame_id > 3 && sco_vis_tick) {
                            sco_vis_driving = omsi_bus != nullptr;
                            apply_sco_script_visibility();
                        }
                    } catch (const std::exception& ex) {
                        log::error(std::string("apply_sco_script_visibility: ") + ex.what());
                    } catch (...) {
                        log::error("apply_sco_script_visibility: unknown exception");
                    }
                    if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: post_sco_visibility");
                }
                // Opacity/hide pass: only when ghost slider, hide-sets, or scene size changed.
                // Touching every alive chunk every frame was ~ms of pure iteration on big maps.
                {
                    static float s_last_op = -1.f;
                    static std::size_t s_last_hid_o = static_cast<std::size_t>(-1);
                    static std::size_t s_last_hid_s = static_cast<std::size_t>(-1);
                    static std::size_t s_last_scene_n = static_cast<std::size_t>(-1);
                    static std::size_t s_last_spline_n = static_cast<std::size_t>(-1);
                    const bool opacity_dirty =
                        ghost || op != s_last_op || hid_o.size() != s_last_hid_o || hid_s.size() != s_last_hid_s ||
                        scene_places.size() != s_last_scene_n || spline_gpu.size() != s_last_spline_n;
                    if (opacity_dirty) {
                        // (only more of them at the end and nothing else changed: those alone. While a big map's
                        //  attached objects go down there are some more nearly every frame)
                        const bool only_more =
                            !ghost && op == s_last_op && hid_o.size() == s_last_hid_o && hid_s.size() == s_last_hid_s &&
                            scene_places.size() >= s_last_scene_n && spline_gpu.size() >= s_last_spline_n;
                        for (std::size_t oi = only_more ? s_last_scene_n : 0; oi < scene_places.size(); ++oi) {
                            auto& sp = scene_places[oi];
                            if (!sp.alive) continue;
                            if (hid_o.count(sp.object_id)) {
                                renderer.set_chunk_visible(sp.chunk, false);
                            } else {
                                // Do NOT force visible=true: Ampel/mesh [visible] (Red/Yellow/Green) is
                                // applied by apply_sco_script_visibility — forcing true shows all lights on.
                                renderer.set_chunk_opacity(sp.chunk, ghost ? op : 1.f);
                            }
                        }
                        for (std::size_t gi = only_more ? s_last_spline_n : 0; gi < spline_gpu.size(); ++gi) {
                            auto& g = spline_gpu[gi];
                            if (!g.alive) continue;
                            const bool hide = hid_s.count(g.id) != 0;
                            for (const auto c : g.chunks) {
                                if (hide) {
                                    renderer.set_chunk_visible(c, false);
                                } else {
                                    // Do not force visible=true — screensize/distance cull owns visibility.
                                    renderer.set_chunk_opacity(c, ghost ? op : 1.f);
                                    renderer.set_chunk_wireframe(c, false);
                                }
                            }
                        }
                        s_last_op = op;
                        s_last_hid_o = hid_o.size();
                        s_last_hid_s = hid_s.size();
                        s_last_scene_n = scene_places.size();
                        s_last_spline_n = spline_gpu.size();
                    }
                }
                // Re-apply OMSI-style cull after any hide/opacity pass.
                {
                    auto _watch = main_watchdog.phase("distance_cull");
                    auto _perf = frame_profiler.scope(MapEditorFrameProfiler::DistanceCull);
                    apply_editor_visual_distance_cull();
                }
            }
            // .sco path editor: view toggles must win over the distance cull above, otherwise the
            // hidden model/path reappears every frame.
            if (sco_path_edit.active) {
                const auto& st = panel.imgui_state();
                for (auto& sp : scene_places) {
                    if (sp.alive && sp.object_id == sco_path_edit.object_id)
                        renderer.set_chunk_visible(sp.chunk, !st.sco_path_hide_model);
                }
                if (sco_path_edit.temp_first >= 0) {
                    // Keep the path-width spline visible and clickable even when the width/rail
                    // reference is hidden ("Ocultar ancho" only hides the rail).
                    for (int ti = 0; ti < sco_path_edit.temp_count; ++ti) {
                        const int si = sco_path_edit.temp_first + ti;
                        if (si < 0 || si >= static_cast<int>(edit_splines.size())) continue;
                        if (auto* g = find_spline_gpu(edit_splines[static_cast<std::size_t>(si)].id))
                            for (const auto c : g->chunks)
                                renderer.set_chunk_visible(c, true);
                    }
                }
            }
            if (edit_mode == EditMode::TrimSpline &&
                trim_preview_chunk != static_cast<std::size_t>(-1)) {
                renderer.set_chunk_visible(trim_preview_chunk, true);
                renderer.set_chunk_highlight(trim_preview_chunk, 0.9f, 1.f, 0.45f, 0.12f);
            }
        }
        interaction_pick_watch.reset();

        // Status line + window title at 10 Hz (ostringstream, ground ray and SetWindowText every frame
        // were idle CPU for text nobody reads at 60 Hz); the title is only set when it changed.
        static int s_status_tick = 0;
        static double s_status_t = 0.0;
        if (++s_status_tick >= 6 && glfwGetTime() - s_status_t >= 0.1) {
            s_status_tick = 0;
            s_status_t = glfwGetTime();
            auto _watch = main_watchdog.phase("frame_status_hud");
            std::ostringstream st;
            float mmx = 0.f, mmy = 0.f, mfw = 1.f, mfh = 1.f;
            input::cursor_to_framebuffer(window, mmx, mmy, mfw, mfh);
            camera.ground_z = camera.target_z;
            float hx = 0.f, hy = 0.f, hz = 0.f;
            bool have_hit = false;
            if (const auto hit = camera.hit_ground_xy(mmx, mmy, mfw, mfh)) {
                hx = hit->x;
                hy = hit->y;
                hz = sample_terrain_editor_xy(hit->x, hit->y);
                have_hit = true;
            }
            st << "tool=" << static_cast<int>(ev.tool) << " target=(" << camera.target_x << "," << camera.target_y
               << "," << camera.target_z << ") r=" << camera.radius << " obj=" << selected_object
               << " sli=" << selected_spline;
            if (have_hit)
                st << " mouse=(" << hx << "," << hy << "," << hz << ") world=(" << (hx + tile_ox) << ","
                   << (hy + tile_oy) << "," << hz << ")";
            if (edit_mode == EditMode::Grab) {
                st << " [GRAB]";
                if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                    (selected_spline >= 0 || selected_object >= 0)) {
                    const int pc = path_align_path_count();
                    st << " align path " << path_align_path_index;
                    if (pc > 1) st << "/" << (pc - 1) << " F9=cycle";
                }
            }
            else if (edit_mode == EditMode::GrabHeight) st << " [HEIGHT]";
            else if (edit_mode == EditMode::GrabLength) st << " [LEN]";
            else if (edit_mode == EditMode::Radius) st << " [RAD]";
            else if (edit_mode == EditMode::Rotate) st << (group_rotate_active ? " [ROT GRUPO]" : " [ROT]");
            else if (edit_mode == EditMode::AttachPickParent) st << " [ATTACH OBJ]";
            else if (edit_mode == EditMode::AttachPickSpline) st << " [ATTACH SPL]";
            else if (edit_mode == EditMode::PickSplineGrad) st << " [PICK GRAD]";
            else if (edit_mode == EditMode::EditSplineGrad) st << " [GRAD]";
            else if (edit_mode == EditMode::SplineFollow) st << " [FOLLOW R]";
            else if (edit_mode == EditMode::NewGrab) st << " [NEW grab 10m]";
            else if (edit_mode == EditMode::NewFollow)
                st << " [NEW sli len=" << new_spline_draft.length << " r=" << new_spline_draft.radius
                   << " skew=" << new_spline_draft.skew_start << ".." << new_spline_draft.skew_end << "]";
            else if (edit_mode == EditMode::NewScoFollow) st << " [NEW sco]";
            else if (edit_mode == EditMode::TrimSpline) st << " [TRIM " << trim_along << "m]";
            if (save_job_active)
                st << " | Guardando " << save_job_i << "/" << save_job_n;
            else if (stream_busy()) st << " | " << stream_status;
            else if (sa_spawn_active)
                st << " | SA spawn pend=" << sa_spawn_queue.size();
            const std::string status = st.str();
            static std::string last_status;
            if (status != last_status) {
                panel.set_status(status);
                last_status = status;
            }
            // FPS (1s window) + editor version in title bar
            static float fps_accum = 0.f;
            static int fps_frames = 0;
            static int fps_display = 0;
            static auto fps_t0 = std::chrono::steady_clock::now();
            const auto fps_now = std::chrono::steady_clock::now();
            fps_accum += std::chrono::duration<float>(fps_now - fps_t0).count();
            fps_t0 = fps_now;
            fps_frames += 6; // this block runs every 6th frame
            if (fps_accum >= 0.5f) {
                fps_display = static_cast<int>(static_cast<float>(fps_frames) / fps_accum + 0.5f);
                fps_accum = 0.f;
                fps_frames = 0;
            }
            const auto gpu = renderer.last_gpu_timing();
            std::string title = std::string(omsi::kEditorProductName) + " " + omsi::kEditorVersion;
            title += std::string(" [") + gfx::backend::label(gfx::backend::active()) + "]";
            {
                char fps_bit[96]{};
                std::snprintf(fps_bit, sizeof(fps_bit), " | %d FPS 1%%=%.0f GPU=%.1fms %s", fps_display,
                              frame_profiler.fps.fps_1pct_low(), gpu.gpu_total_ms, frame_profiler.fps.bound());
                title += fps_bit;
            }
            if (stream_busy())
                title += " | streaming...";
            else if (save_job_active)
                title += " | guardando...";
            title += " | " + cfg.global.friendly_name;
            static std::string s_last_title;
            if (title != s_last_title) {
                s_last_title = title;
                glfwSetWindowTitle(window, title.c_str());
            }
        }

        // Busy toast state for ImGui (bottom-right spinner + %).
        {
            auto& bst = panel.imgui_state();
            bst.boot_screen = false; // main loop reached: the editor is usable, back to the small toast
            if (save_job_active) {
                bst.busy_overlay = true;
                bst.busy_spinner = true;
                bst.busy_title = omsi::ui::i18n::tr_lit("Guardando mapa");
                bst.busy_detail = "Tile " + std::to_string(save_job_i) + "/" + std::to_string(save_job_n);
                bst.busy_progress = (save_job_n > 0)
                                        ? static_cast<float>(save_job_i) / static_cast<float>(save_job_n)
                                        : 0.f;
            } else if (stream_busy()) {
                bst.busy_overlay = true;
                bst.busy_spinner = true;
                bst.busy_title = omsi::ui::i18n::tr_lit("Cargando tiles");
                bst.busy_detail = stream_status;
                bst.busy_progress = stream_progress_frac;
            } else if (sa_spawn_active && !sa_spawn_queue.empty()) {
                bst.busy_overlay = true;
                bst.busy_spinner = true;
                bst.busy_title = omsi::ui::i18n::tr_lit("Cargando attachments");
                {
                    const std::size_t ei = sa_spawn_queue.front();
                    std::string detail = omsi::ui::i18n::tr_lit("Pendientes: ") + std::to_string(sa_spawn_queue.size());
                    if (ei < edit_spline_attachments.size()) {
                        const auto& e = edit_spline_attachments[ei];
                        std::string map_name =
                            "tile_" + std::to_string(e.tile_gx) + "_" + std::to_string(e.tile_gy) + ".map";
                        for (const auto& t : world.tiles()) {
                            if (t.grid_x == e.tile_gx && t.grid_y == e.tile_gy) {
                                map_name = omsi::path_utf8(t.path.filename());
                                break;
                            }
                        }
                        detail += " | id=" + std::to_string(e.att.instance_id) + " " + map_name;
                    }
                    bst.busy_detail = std::move(detail);
                }
                    bst.busy_progress = (sa_spawn_wave > 0)
                                        ? 1.f - static_cast<float>(sa_spawn_queue.size()) /
                                                    static_cast<float>(sa_spawn_wave)
                                        : -1.f;
            } else if (now < undo_toast_until && !undo_toast_title.empty()) {
                bst.busy_overlay = true;
                bst.busy_spinner = false;
                bst.busy_title = undo_toast_title;
                bst.busy_detail = undo_toast_detail;
                bst.busy_progress = -1.f;
            } else {
                bst.busy_overlay = false;
                bst.busy_spinner = false;
                bst.busy_progress = -1.f;
                bst.busy_title.clear();
                bst.busy_detail.clear();
            }
        }

        const float aspect = (fbw > 0 && fbh > 0) ? static_cast<float>(fbw) / static_cast<float>(fbh) : 16.f / 9.f;
        float wvp_t[16]{};
        camera.build_world_view_proj(aspect, wvp_t);
        renderer.set_world_view_proj(wvp_t);
        {
            // (what is right before the eye is placed against it, not against the map's origin kilometres away)
            float turn_t[16]{}, hi[3]{}, lo[3]{};
            camera.build_view_rot_proj(aspect, turn_t);
            camera.eye_exact(hi, lo);
            renderer.set_view_exact(turn_t, hi, lo);
        }
        update_renderer_tile_cull();

        const float elapsed = std::chrono::duration<float>(now - loop_start).count();
        // Wait ~10s so SCO/spline textures finish uploading before capture.
        constexpr float kScreenshotAtSec = 10.f;
        if (cfg.verify_mode) {
            if (!shot0 && elapsed >= kScreenshotAtSec) {
                const auto path = cfg.screenshot_path.empty() ? std::filesystem::path("editor_entry0.bmp")
                                                             : cfg.screenshot_path;
                renderer.set_pending_screenshot(path);
                shot0 = true;
                log::info("editor capture after " + std::to_string(elapsed) + "s");
            }
            if (elapsed >= kScreenshotAtSec + 1.5f) glfwSetWindowShouldClose(window, GLFW_TRUE);
        } else if (!cfg.screenshot_path.empty() && !shot0 && elapsed >= kScreenshotAtSec) {
            renderer.set_pending_screenshot(cfg.screenshot_path);
            shot0 = true;
        }
        // Test framing (OMSI_SHOT_CAM): "dx:dy:dz:radius:theta:phi;..." - from 40 s on, every OMSI_SHOT_CAM_DT s (6) the
        // next view around the start point (the entrypoint), the editor UI left as it is (for UI-script captures)
        {
            static std::vector<std::array<float, 6>> s_cams;
            static bool s_cam_init = false;
            static float s_cam_t0 = 0.f, s_cam_dt = 6.f, s_bx = 0.f, s_by = 0.f, s_bz = 0.f;
            static int s_cam_i = -1;
            if (!s_cam_init) {
                s_cam_init = true;
                if (const char* env = std::getenv("OMSI_SHOT_CAM")) {
                    std::string all(env);
                    std::size_t p = 0;
                    while (p < all.size()) {
                        auto e = all.find(';', p);
                        if (e == std::string::npos) e = all.size();
                        std::array<float, 6> v{0.f, 0.f, 0.f, 40.f, 0.f, 1.f};
                        std::size_t q = p;
                        for (int k = 0; k < 6 && q < e; ++k) {
                            auto c = all.find(':', q);
                            if (c == std::string::npos || c > e) c = e;
                            try { v[static_cast<std::size_t>(k)] = std::stof(all.substr(q, c - q)); } catch (...) {}
                            q = c + 1;
                        }
                        s_cams.push_back(v);
                        p = e + 1;
                    }
                    if (const char* d = std::getenv("OMSI_SHOT_CAM_DT")) s_cam_dt = (std::max)(1.f, static_cast<float>(std::atof(d)));
                    s_cam_t0 = 40.f;
                    if (const char* t = std::getenv("OMSI_SHOT_CAM_T0")) s_cam_t0 = (std::max)(0.f, static_cast<float>(std::atof(t)));
                }
            }
            if (!s_cams.empty() && elapsed >= s_cam_t0) {
                const int want = (std::min)(static_cast<int>((elapsed - s_cam_t0) / s_cam_dt), static_cast<int>(s_cams.size()) - 1);
                if (want != s_cam_i) {
                    if (s_cam_i < 0) {
                        s_bx = camera.target_x;
                        s_by = camera.target_y;
                        s_bz = camera.target_z;
                    }
                    s_cam_i = want;
                    const auto& v = s_cams[static_cast<std::size_t>(want)];
                    camera.target_x = s_bx + v[0];
                    camera.target_y = s_by + v[1];
                    camera.target_z = s_bz + v[2];
                    camera.ground_z = camera.target_z;
                    camera.radius = v[3];
                    camera.theta = v[4];
                    camera.phi = v[5];
                    camera.reset_mouse();
                    log::info("shot cam " + std::to_string(want));
                }
                // OMSI_SHOT_CAM_SPIN=<rad/s>: the view keeps turning (benchmarks: a still camera reuses the last
                // frame's scene and measures nothing)
                static const float s_cam_spin = [] {
                    const char* e = std::getenv("OMSI_SHOT_CAM_SPIN");
                    return e && *e ? static_cast<float>(std::atof(e)) : 0.f;
                }();
                static float s_cam_last = -1.f;
                if (s_cam_spin != 0.f && s_cam_last >= 0.f) {
                    camera.theta += s_cam_spin * (elapsed - s_cam_last);
                    camera.reset_mouse();
                }
                s_cam_last = elapsed;
                // OMSI_SHOT_CAM_QUIT=1: close once the last view had its OMSI_SHOT_CAM_DT (benchmarks)
                static const bool s_cam_quit = std::getenv("OMSI_SHOT_CAM_QUIT") != nullptr;
                if (s_cam_quit && elapsed >= s_cam_t0 + s_cam_dt * static_cast<float>(s_cams.size()))
                    glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
        }
        // Test hook (FEDITOR_TEST_BOARD=<file>): the camera beside whoever gets into a parked car (the traffic writes where in
        // that file), a picture every 0.35 s: shots/board_<n>.bmp
        {
            static const char* const s_board = std::getenv("FEDITOR_TEST_BOARD");
            static double s_from = -1.0;
            static int s_n = 0;
            if (s_board) {
                std::error_code ec;
                if (const std::filesystem::path f(s_board); s_from < 0.0 && std::filesystem::exists(f, ec)) {
                    float v[5]{};
                    {
                        std::ifstream in(f);
                        for (auto& a : v) in >> a;
                    }
                    std::filesystem::remove(f, ec);
                    if (v[3] != 0.f || v[4] != 0.f) {
                        s_from = glfwGetTime();
                        camera.target_x = v[0], camera.target_y = v[1], camera.target_z = camera.ground_z = v[2] + 0.8f;
                        camera.radius = 6.f;
                        camera.phi = 1.15f;
                        // (on the side of the door, a little ahead: whichever angle puts the eye there)
                        float best = -1e9f;
                        for (float a = 0.f, keep = 0.f; a < 6.4f; a += 0.1f) {
                            camera.theta = a;
                            float x = 0.f, y = 0.f, z = 0.f;
                            camera.eye_position(x, y, z);
                            const float d = (x - v[0]) * (v[3] - 0.5f * v[4]) + (y - v[1]) * (v[4] + 0.5f * v[3]);
                            if (d > best) best = d, keep = a;
                            if (a + 0.1f >= 6.4f) camera.theta = keep;
                        }
                        camera.reset_mouse();
                    }
                }
                if (s_from >= 0.0 && glfwGetTime() - s_from > 0.35 * (s_n % 12)) {
                    renderer.set_pending_screenshot(std::filesystem::path("shots") / ("board_" + std::to_string(100 + s_n) + ".bmp"));
                    if (++s_n % 12 == 0) s_from = -1.0;
                }
            }
        }
        // Test hook (OMSI_TEST_SLI_BAKE="folder|id,id,..."): bakes those splines there once their tile is loaded and
        // puts the result next to them (6 m to the side) - on screen only, nothing is saved.
        {
            static int s_bake_test = std::getenv("OMSI_TEST_SLI_BAKE") ? 1 : 0;
            if (s_bake_test == 1 && elapsed > 20.f) {
                const std::string all = std::getenv("OMSI_TEST_SLI_BAKE");
                const auto bar = all.find('|');
                std::vector<map::SplineInst> pack;
                std::size_t want = 0;
                std::stringstream ids(bar == std::string::npos ? std::string{} : all.substr(bar + 1));
                for (std::string one; std::getline(ids, one, ',');) {
                    ++want;
                    const int id = std::atoi(one.c_str());
                    for (const auto& s : edit_splines)
                        if (s.id == id) {
                            pack.push_back(s);
                            break;
                        }
                }
                if (want > 0 && pack.size() == want) {
                    s_bake_test = 2;
                    const auto baked = editor::bake_splines_to_sco(pack, cfg.omsi_root, all.substr(0, bar), "bake_test");
                    log::info("sli_bake_test sco=" + omsi::path_utf8(baked.sco_path) + " helper=" + omsi::path_utf8(baked.helper_sco_path) +
                              " paths=" + std::to_string(baked.path_count) + " verts=" + std::to_string(baked.vertex_count) +
                              " error=" + baked.error);
                    for (const auto& sco_file : {baked.helper_sco_path, baked.sco_path}) {
                        if (sco_file.empty()) continue;
                        map::MapObjectInst o{};
                        o.id = next_object_id();
                        o.sco_path = sco_file;
                        o.position.x = baked.cx + 6.f;
                        o.position.y = baked.cy;
                        o.position.z = baked.cz;
                        fill_sco_map_extras(o);
                        edit_objects.push_back(o);
                        spawn_editor_object_gpu(edit_objects.back());
                        mark_path_rails_dirty(o.id, true);
                    }
                }
            }
        }
        // Test tour (OMSI_SHOT_TOUR): "label:gx:gy:lx:ly:id:hour:radius:theta:phi;..." - streams the tile of each
        // object, frames it, sets the hour, and writes shots/<label>.bmp; closes the editor at the end.
        {
            struct ShotStop {
                std::string label;
                int gx = 0, gy = 0;
                float lx = 0.f, ly = 0.f;
                std::int32_t id = 0;
                float hour = 13.f, radius = 20.f, theta = -1.f, phi = -1.f, dz = 0.f;
            };
            static std::vector<ShotStop> s_tour;
            static bool s_tour_init = false;
            static std::size_t s_ti = 0;
            static int s_stage = 0;
            static float s_t = 0.f;
            if (!s_tour_init) {
                s_tour_init = true;
                if (const char* env = std::getenv("OMSI_SHOT_TOUR")) {
                    std::string all(env);
                    std::size_t p = 0;
                    while (p < all.size()) {
                        auto e = all.find(';', p);
                        if (e == std::string::npos) e = all.size();
                        const std::string item = all.substr(p, e - p);
                        p = e + 1;
                        std::vector<std::string> f;
                        std::size_t q = 0;
                        while (q <= item.size()) {
                            auto c = item.find(':', q);
                            if (c == std::string::npos) c = item.size();
                            f.push_back(item.substr(q, c - q));
                            q = c + 1;
                        }
                        if (f.size() < 8) continue;
                        ShotStop st{};
                        try {
                            st.label = f[0];
                            st.gx = std::stoi(f[1]);
                            st.gy = std::stoi(f[2]);
                            st.lx = std::stof(f[3]);
                            st.ly = std::stof(f[4]);
                            st.id = std::stoi(f[5]);
                            st.hour = std::stof(f[6]);
                            st.radius = std::stof(f[7]);
                            if (f.size() > 8) st.theta = std::stof(f[8]);
                            if (f.size() > 9) st.phi = std::stof(f[9]);
                            if (f.size() > 10) st.dz = std::stof(f[10]);
                        } catch (...) {
                            continue;
                        }
                        s_tour.push_back(st);
                    }
                    log::info("shot tour stops=" + std::to_string(s_tour.size()));
                }
            }
            if (!s_tour.empty() && elapsed > 8.f) {
                ui::set_hide_all_ui(true);
                static const bool s_tour_rails = std::getenv("OMSI_SHOT_RAILS") != nullptr;
                if (!s_tour_rails)
                    for (auto& r : path_rails)
                        if (r.alive) renderer.set_chunk_visible(r.chunk, false);
                if (s_ti >= s_tour.size()) {
                    if (s_stage != 99) {
                        s_stage = 99;
                        s_t = elapsed;
                    } else if (elapsed - s_t > 2.f) {
                        glfwSetWindowShouldClose(window, GLFW_TRUE);
                    }
                } else {
                    auto& st = s_tour[s_ti];
                    const auto [wx, wy] = world_from_tile_local(st.lx, st.ly, st.gx, st.gy);
                    if (s_stage == 0) {
                        panel.imgui_state().sim_hour = st.hour;
                        map::EntryPoint ep{};
                        ep.position.x = wx;
                        ep.position.y = wy;
                        ep.position.z = camera.target_z;
                        ep.position_local = ep.position;
                        ep.rotation_quat.w = 1.f;
                        ep.name = st.label;
                        // (id -1: the test bus, OMSI_TEST_SPAWN_BUS, wherever it stands)
                        // (id -2: the test bus from its driver's seat camera)
                        // (the bus stops wait for the bus where it spawns: moving the camera first moved its spawn too)
                        if (st.id != -1 && st.id != -2 && st.id != -3) teleport_camera_to_entrypoint(ep, "shot_tour");
                        // (OMSI_TOUR_DRIVE_AI: the bus drives itself as an AI bus - its lanes, lights, stops)
                        static const bool s_tour_drive_ai = std::getenv("OMSI_TOUR_DRIVE_AI") != nullptr;
                        if (s_tour_drive_ai && omsi_bus) panel.imgui_state().drive_ai_bus = true;
                        s_stage = 1;
                        s_t = elapsed;
                    } else if (s_stage == 1) {
                        // wait for the object (its tile streams in), then frame it
                        float oz = -1.e9f;
                        const bool in_cab = st.id == -2;
                        const bool follow = st.id == -3; // (id -3: the bus's outside camera, riding along)
                        const bool on_bus = st.id == -1 || in_cab || follow;
                        if (on_bus) {
                            if (omsi_bus && omsi_bus->age > 8.f) oz = omsi_bus->z + 1.6f + st.dz;
                        } else
                            for (const auto& sp2 : scene_places)
                                if (sp2.alive && sp2.object_id == st.id) {
                                    oz = sp2.tz + sp2.height * 0.4f + st.dz;
                                    break;
                                }
                        if (oz > -1.e8f || elapsed - s_t > (on_bus ? 90.f : 45.f)) {
                            // (the test bus is driven: its seat camera put every shot in the cab whatever the
                            //  orbit asked - out of the driver's view for the tour's own camera)
                            if (follow && omsi_bus) {
                                bus_drive_active = true;
                                camera.editor_nav = false;
                                bus_cam_mode = 2;
                                bus_cam_need_snap = true;
                                apply_bus_camera(*omsi_bus);
                                if (st.radius > 1.f) camera.radius = st.radius;
                                // theta: turned that far from behind the bus; phi: the view's height angle
                                if (st.theta >= 0.f) bus_cam_look_dth = st.theta;
                                if (st.phi >= 0.f) bus_cam_look_dph = st.phi - 1.2f;
                                apply_bus_camera(*omsi_bus);
                            } else if (in_cab && omsi_bus) {
                                // the driver's seat (the bus's standard driver camera), as the bus starts
                                bus_drive_active = true;
                                camera.editor_nav = false;
                                bus_cam_mode = 1;
                                bus_cam_driver_idx = (std::max)(0, omsi_bus->doc.std_driver_camera_index);
                                bus_cam_need_snap = true;
                                apply_bus_camera(*omsi_bus);
                            } else {
                                if (on_bus && bus_drive_active) exit_bus_drive();
                                camera.target_x = on_bus && omsi_bus ? omsi_bus->x : wx - tile_ox;
                                camera.target_y = on_bus && omsi_bus ? omsi_bus->y : wy - tile_oy;
                                if (oz > -1.e8f) camera.target_z = oz;
                                camera.ground_z = camera.target_z;
                                camera.radius = st.radius;
                                if (st.theta >= 0.f) camera.theta = st.theta;
                                if (st.phi >= 0.f) camera.phi = st.phi;
                                camera.reset_mouse();
                            }
                            log::info("shot tour " + st.label + (oz > -1.e8f ? " found" : " NOT FOUND") + " id=" +
                                      std::to_string(st.id));
                            {
                                // diagnostics for the test shots: script vars, attachments of this object
                                std::string dv;
                                for (const char* vn : {"clock_hand_hour", "clock_hand_minute", "Werbung"})
                                    dv += std::string(" ") + vn + "=" + std::to_string(scenery_scripts.float_var(st.id, vn));
                                int kids = 0, kids_alive = 0;
                                for (const auto& a : edit_attachments) {
                                    if (a.parent_id != st.id) continue;
                                    ++kids;
                                    for (const auto& sp3 : scene_places)
                                        if (sp3.alive && sp3.object_id == a.child_id) {
                                            ++kids_alive;
                                            log::info("shot tour child " + std::to_string(a.child_id) + " at (" +
                                                      std::to_string(sp3.tx) + "," + std::to_string(sp3.ty) + "," +
                                                      std::to_string(sp3.tz) + ") parent z=" + std::to_string(oz));
                                            break;
                                        }
                                }
                                log::info("shot tour diag" + dv + " attach=" + std::to_string(kids) + " alive=" +
                                          std::to_string(kids_alive) + " edit_attachments=" +
                                          std::to_string(edit_attachments.size()) + " tiles=" +
                                          std::to_string(world.tiles().size()));
                                for (const auto& t : world.tiles())
                                    if (t.grid_x == st.gx && t.grid_y == st.gy)
                                        log::info("shot tour tile (" + std::to_string(t.grid_x) + "," + std::to_string(t.grid_y) +
                                                  ") objects=" + std::to_string(t.objects.size()) + " attachments=" +
                                                  std::to_string(t.attachments.size()));
                                for (const auto& t : world.tiles())
                                    for (const auto& a : t.attachments)
                                        if (a.parent_id == st.id || a.child_id == st.id + 1)
                                            log::info("shot tour tile-att child=" + std::to_string(a.child_id) + " parent=" +
                                                      std::to_string(a.parent_id) + " ap=" + std::to_string(a.attach_point_index) +
                                                      " inst=" + std::to_string(a.extra_rot_y) + " sco=" + omsi::path_utf8(a.sco_path.filename()));
                                for (const auto& a : edit_attachments)
                                    if (a.child_id == st.id + 1)
                                        log::info("shot tour edit-att child=" + std::to_string(a.child_id) + " parent=" +
                                                  std::to_string(a.parent_id));
                            }
                            s_stage = 2;
                            s_t = elapsed;
                        }
                    } else if (s_stage == 2 && elapsed - s_t > 9.f) {
                        for (const auto& sp4 : scene_places)
                            if (sp4.alive && sp4.object_id == st.id)
                                log::info("shot tour chunk " + renderer.chunk_debug_line(sp4.chunk) + " applied=" +
                                          std::to_string(sp4.text_applied.size()));
                        log::info("shot tour capture " + st.label + " script=" +
                                  std::to_string(scenery_scripts.script_state(st.id)) + " hour=" +
                                  std::to_string(scenery_scripts.float_var(st.id, "clock_hand_hour")) + " werbung=" +
                                  std::to_string(scenery_scripts.float_var(st.id, "Werbung")));
                        std::error_code mec;
                        std::filesystem::create_directories("shots", mec);
                        renderer.set_pending_screenshot(std::filesystem::path("shots") / (st.label + ".bmp"));
                        s_stage = 3;
                        s_t = elapsed;
                    } else if (s_stage == 3 && elapsed - s_t > 1.f) {
                        ++s_ti;
                        s_stage = 0;
                    }
                }
            }
        }

        editor_logic_watch.reset();
        frame_profiler.end_segment(MapEditorFrameProfiler::EditorLogic);
        if (imgui_overlay.active()) {
            auto _watch_imgui = main_watchdog.phase("imgui_build");
            frame_profiler.begin_segment();
            imgui_overlay.begin_frame();
            // ---- the side panel follows the selection live (gizmo, handles, grade tools, keys): length, radius,
            // position, grades... were only read when it was picked. Not while one of its fields is held / typed in.
            {
                static int s_idle = 0;
                s_idle = ImGui::IsAnyItemActive() ? 0 : s_idle + 1;
                if (s_idle > 2) {
                    if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
                        const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                        ui::EditorSplineProps p{};
                        p.valid = true;
                        p.id = s.id;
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
                        p.prev_id = s.prev_id;
                        p.next_id = s.next_id;
                        panel.sync_imgui_live_spline(p);
                    }
                    if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size()) {
                        const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                        const auto [wx, wy] = editor_to_world_xy(o.position.x, o.position.y);
                        const auto [hgx, hgy] = object_home_tile(o.id, wx, wy);
                        const auto [lx, ly] = tile_local_from_world(wx, wy, hgx, hgy);
                        ui::EditorObjectProps p{};
                        p.valid = true;
                        p.id = o.id;
                        p.x = lx;
                        p.y = ly;
                        p.z = o.position.z;
                        p.rot = o.rotation_deg.x;
                        p.pitch = o.rotation_deg.y;
                        p.bank = o.rotation_deg.z;
                        if (const auto* a = find_attach_for_child(o.id)) p.rot = a->extra_rot_x, p.pitch = a->extra_rot_y2, p.bank = a->extra_rot_z;
                        panel.sync_imgui_live_object(p);
                    }
                }
            }
            // ---- Spline handles: union balls + gradient circles (screen-space) ----
            {
                auto _w_sh = main_watchdog.phase("imgui.spline_handles");
                auto _perf_sh = frame_profiler.scope(MapEditorFrameProfiler::SplineHandles);
                // Project in framebuffer space (same as pickers), then map to ImGui display coords.
                float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f;
                input::cursor_to_framebuffer(window, mx, my, fw, fh);
                const ImGuiIO& io = ImGui::GetIO();
                const float disp_w = (io.DisplaySize.x > 1.f) ? io.DisplaySize.x : fw;
                const float disp_h = (io.DisplaySize.y > 1.f) ? io.DisplaySize.y : fh;
                const float sx_to_imgui = (fw > 1.f) ? (disp_w / fw) : 1.f;
                const float sy_to_imgui = (fh > 1.f) ? (disp_h / fh) : 1.f;

                const float aspect_h = (fw > 0.f && fh > 0.f) ? fw / fh : 16.f / 9.f;
                float wvp_h[16]{};
                camera.build_world_view_proj(aspect_h, wvp_h);

                int hit = -1;
                std::vector<SplineHandleHit> handles;
                // Spline handles only exist in the Spline tool. In Objects/Tiles/etc. the
                // collection is skipped entirely (no nodes drawn, and less CPU). The .sco path
                // editor can also hide them for a cleaner rail-only view.
                const bool hide_sco_nodes = (sco_path_edit.active && panel.imgui_state().sco_path_hide_nodes) ||
                                            panel.imgui_state().hide_nodes; // Vista > Ocultar nodos
                // AA path autofill: no spline nodes (only path ends hover / click)
                const bool spline_tool =
                    (ev.tool == ui::EditorTool::Spline || sco_path_edit.active) && !hide_sco_nodes &&
                    !autofill_path_mode && !sco_path_edit.aa_mode &&
                    !bus_drive_active; // (nor at the wheel: 6 ms a picture on a big map)
                // __try/SEH no usable aqui (C2712 con objetos C++). Collect endurecido + logs.
                if (spline_tool) try {
                    const int hover_idx = pick_spline_index(mx, my, fw, fh, wvp_h);
                    collect_spline_handles(handles, fw, fh, wvp_h, hover_idx,
                                           editor_ui_settings.union_ball_screen_pct,
                                           editor_ui_settings.grad_circle_screen_pct);
                    hit = pick_spline_handle(mx, my, handles);
                } catch (const std::exception& ex) {
                    std::fprintf(stderr, "[nodo] exception collect/pick: %s\n", ex.what());
                    std::fflush(stderr);
                    log::error(std::string("[nodo] exception collect/pick: ") + ex.what());
                    handles.clear();
                    hit = -1;
                } catch (...) {
                    std::fputs("[nodo] exception desconocida collect/pick\n", stderr);
                    std::fflush(stderr);
                    log::error("[nodo] exception desconocida collect/pick");
                    handles.clear();
                    hit = -1;
                }

                const bool handle_click_ok =
                    (edit_mode == EditMode::None || edit_mode == EditMode::PickSplineGrad) &&
                    !grabbing && !rotating && !xyz_gizmo_hot;
                if (handle_click_ok && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                    !ImGui::GetIO().WantCaptureMouse) {
                    std::fprintf(stderr, "[nodo] click hit=%d handles=%zu mode=%d\n", hit,
                                 handles.size(), static_cast<int>(edit_mode));
                    std::fflush(stderr);
                    log::info("[nodo] click hit=" + std::to_string(hit) +
                              " handles=" + std::to_string(handles.size()));
                }
                try {
                    if (handle_click_ok && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hit >= 0 &&
                        hit < static_cast<int>(handles.size()) && !ImGui::GetIO().WantCaptureMouse) {
                        const auto& hh = handles[static_cast<std::size_t>(hit)];
                        chain_sel_handle_spline = hh.spline_id;
                        chain_sel_handle_partner = hh.partner_id;
                        chain_sel_handle_kind =
                            (hh.kind == SplineHandleHit::Kind::UnionBall) ? 1 : 2;
                        chain_sel_handle_start_side = hh.is_start_side;
                        if (hh.kind == SplineHandleHit::Kind::UnionBall) {
                            selected_spline = -1;
                            group_sel_spl.clear();
                            group_sel_spl_ids.clear();
                            group_sel_obj.clear();
                            group_sel_obj_ids.clear();
                            if (edit_mode == EditMode::PickSplineGrad) {
                                edit_mode = EditMode::None;
                                panel.set_status(omsi::ui::i18n::tr_lit("Nodo seleccionado — G=mover"));
                            }
                            node_click_suppress_body_pick = true;
                            if (hh.partner_id != 0) {
                                const std::int32_t end_id =
                                    hh.is_start_side ? hh.partner_id : hh.spline_id;
                                const std::int32_t start_id =
                                    hh.is_start_side ? hh.spline_id : hh.partner_id;
                                log::info("[nodo] une final de spline id=" + std::to_string(end_id) +
                                          " y el inicio de spline id=" + std::to_string(start_id));
                            } else if (hh.is_start_side) {
                                log::info("[nodo] nodo de inicio de spline id=" +
                                          std::to_string(hh.spline_id));
                            } else {
                                log::info("[nodo] nodo final de spline id=" +
                                          std::to_string(hh.spline_id) + " sin next id");
                            }
                        } else {
                            // Middle node (GradCircle): select the node only, never re-pick the body.
                            node_click_suppress_body_pick = true;
                            panel.set_status(omsi::ui::i18n::tr_lit("Nodo medio seleccionado - G=panza/gradientes"));
                        }
                    } else if (handle_click_ok && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                               hit < 0 && !ImGui::GetIO().WantCaptureMouse) {
                        chain_sel_handle_kind = 0;
                        chain_sel_handle_spline = 0;
                        chain_sel_handle_partner = 0;
                    }
                } catch (const std::exception& ex) {
                    std::fprintf(stderr, "[nodo] exception select: %s\n", ex.what());
                    std::fflush(stderr);
                    log::error(std::string("[nodo] exception select: ") + ex.what());
                    chain_sel_handle_kind = 0;
                    chain_sel_handle_spline = 0;
                    chain_sel_handle_partner = 0;
                } catch (...) {
                    std::fputs("[nodo] exception desconocida select\n", stderr);
                    std::fflush(stderr);
                    log::error("[nodo] exception desconocida select");
                    chain_sel_handle_kind = 0;
                    chain_sel_handle_spline = 0;
                    chain_sel_handle_partner = 0;
                }
                // NO borrar chain_sel cuando selected_spline < 0: el nodo vive solo.

                auto to_imgui = [&](float px, float py) -> ImVec2 {
                    return ImVec2(px * sx_to_imgui, py * sy_to_imgui);
                };

                if (ImDrawList* dl = ImGui::GetBackgroundDrawList()) {
                    for (int i = 0; i < static_cast<int>(handles.size()); ++i) {
                        const auto& h = handles[static_cast<std::size_t>(i)];
                        const bool is_hit = (i == hit);
                        // Nodo: solo la bola azul (sel) / naranja (hover). Nunca resaltar el body.
                        const bool is_sel =
                            chain_sel_handle_kind != 0 &&
                            ((chain_sel_handle_kind == 1 && h.kind == SplineHandleHit::Kind::UnionBall &&
                              ((h.spline_id == chain_sel_handle_spline &&
                                h.is_start_side == chain_sel_handle_start_side) ||
                               (h.partner_id == chain_sel_handle_spline &&
                                h.spline_id == chain_sel_handle_partner) ||
                               (h.spline_id == chain_sel_handle_partner &&
                                h.partner_id == chain_sel_handle_spline))) ||
                             (chain_sel_handle_kind == 2 && h.kind == SplineHandleHit::Kind::GradCircle &&
                              h.spline_id == chain_sel_handle_spline));
                        ImU32 col = IM_COL32(255, 255, 255, 180);
                        if (h.kind == SplineHandleHit::Kind::GradCircle) {
                            // Nodo medio: idle naranja, hover amarillo, seleccionado rojo.
                            col = is_sel ? IM_COL32(255, 60, 60, 255)
                                         : (is_hit ? IM_COL32(255, 240, 90, 240)
                                                   : IM_COL32(255, 160, 40, 200));
                        } else {
                            // Extremos: idle blanco, hover amarillo, seleccionado rojo.
                            col = is_sel ? IM_COL32(255, 60, 60, 255)
                                         : (is_hit ? IM_COL32(255, 240, 90, 240)
                                                   : IM_COL32(255, 255, 255, 180));
                        }
                        const ImVec2 c = to_imgui(h.screen_x, h.screen_y);
                        const float r = h.radius_px * 0.5f * (sx_to_imgui + sy_to_imgui);
                        dl->AddCircleFilled(c, r, col, 24);
                        dl->AddCircle(c, r, IM_COL32(0, 0, 0, 160), 24, 1.5f);
                    }
                }
                // Sin highlight de arista/body: el nodo es solo la bola.
            }
            draw_collision_debug(); // Vista > Colisiones > Ver colisiones
            buses_frame();          // the Buses window, a bus carried with the mouse
            bus_ed_frame();         // Herramientas > Editar bus: 3D marks, light test, the save question
            // ---- AA rail end highlight: the end of the path rail under the mouse lights up (yellow), the picked
            // start A in red, fading along the rail over 0.1 .. 1 m. Only in AA path autofill, never otherwise.
            if (autofill_path_mode && !(sco_path_edit.active && sco_path_edit.aa_mode)) { // (the path editor draws its own, live)
                float amx = 0.f, amy = 0.f, afw = 1.f, afh = 1.f;
                input::cursor_to_framebuffer(window, amx, amy, afw, afh);
                float awvp[16]{};
                camera.build_world_view_proj((afw > 0.f && afh > 0.f) ? afw / afh : 16.f / 9.f, awvp);
                const ImGuiIO& aio = ImGui::GetIO();
                const float ax_s = (afw > 1.f && aio.DisplaySize.x > 1.f) ? aio.DisplaySize.x / afw : 1.f;
                const float ay_s = (afh > 1.f && aio.DisplaySize.y > 1.f) ? aio.DisplaySize.y / afh : 1.f;
                const float fade_m = std::clamp(camera.radius * 0.02f, 0.1f, 1.f);
                const float half_w = std::clamp(fade_m * 0.35f, 0.05f, 0.3f);
                auto draw_end = [&](const PathEndpointPick& p, int r, int g, int b) {
                    if (!p.valid) return;
                    const float h = p.heading_deg * (3.14159265f / 180.f);
                    // into the path: forward at its start, backwards at its end
                    float dx = std::sin(h), dy = std::cos(h);
                    if (!p.is_start) {
                        dx = -dx;
                        dy = -dy;
                    }
                    const float nx = dy, ny = -dx; // across the rail
                    ImDrawList* dl = ImGui::GetBackgroundDrawList();
                    constexpr int kSteps = 10;
                    for (int i = 0; i < kSteps; ++i) {
                        const float t0 = fade_m * static_cast<float>(i) / kSteps;
                        const float t1 = fade_m * static_cast<float>(i + 1) / kSteps;
                        const float z = p.z + 0.04f;
                        float s[4][2];
                        const float pts[4][2] = {{p.x + dx * t0 + nx * half_w, p.y + dy * t0 + ny * half_w},
                                                 {p.x + dx * t1 + nx * half_w, p.y + dy * t1 + ny * half_w},
                                                 {p.x + dx * t1 - nx * half_w, p.y + dy * t1 - ny * half_w},
                                                 {p.x + dx * t0 - nx * half_w, p.y + dy * t0 - ny * half_w}};
                        bool ok = true;
                        for (int k = 0; k < 4 && ok; ++k) {
                            ok = world_xy_to_screen(pts[k][0], pts[k][1], z, afw, afh, awvp, s[k][0], s[k][1]);
                            s[k][0] *= ax_s;
                            s[k][1] *= ay_s;
                        }
                        if (!ok) continue;
                        const int a = static_cast<int>(235.f * (1.f - static_cast<float>(i) / kSteps));
                        dl->AddQuadFilled(ImVec2(s[0][0], s[0][1]), ImVec2(s[1][0], s[1][1]), ImVec2(s[2][0], s[2][1]),
                                          ImVec2(s[3][0], s[3][1]), IM_COL32(r, g, b, a));
                        if (i == 0)
                            dl->AddLine(ImVec2(s[0][0], s[0][1]), ImVec2(s[3][0], s[3][1]), IM_COL32(r, g, b, 255), 3.f);
                    }
                };
                const PathEndpointPick hov = pick_path_endpoint_near_mouse(amx, amy, afw, afh, awvp);
                const bool hov_is_a = autofill_path_a.valid && hov.valid && hov.owner_id == autofill_path_a.owner_id &&
                                      hov.path_index == autofill_path_a.path_index &&
                                      hov.from_object == autofill_path_a.from_object &&
                                      hov.is_start == autofill_path_a.is_start;
                if (!hov_is_a) draw_end(hov, 255, 220, 60);
                draw_end(autofill_path_a, 255, 45, 35);
            }
            // ---- XYZ move gizmo (BeamNG-style): red X, green Y, blue Z arrows on the selected .sco / .sli.
            // Dragging an arrow edits the same X/Y/Z fields as the side panel (same undo, wireframe preview while
            // dragging, textured mesh applied automatically on release). Vista > Ayudas del editor > Flechas XYZ.
            // Axes: world, or local = the object's / spline's own rotation (F8 or the panel button).
            {
                auto _w_gz = main_watchdog.phase("imgui.xyz_gizmo");
                static int s_gz_drag = -1; // axis being dragged: 0 X, 1 Y, 2 Z
                static bool s_gz_drive = false; // the start node picked alone: X / Y run the G move
                static bool s_nd_drive = false; // a middle / end node picked alone: X / Y run the G move
                static bool s_gz_spline = false;
                static std::int32_t s_gz_id = 0;
                static float s_gz_m0x = 0.f, s_gz_m0y = 0.f;
                static float s_gz_ax = 0.f, s_gz_ay = 0.f; // framebuffer px per metre along the dragged axis
                static float s_gz_p0[3] = {0.f, 0.f, 0.f};  // X/Y/Z fields at the press
                static float s_gz_dir[3] = {1.f, 0.f, 0.f}; // world direction of the dragged axis
                static float s_gz_last = 0.f;
                static bool s_gz_first = false;
                int gz_hover = -1;
                float gz_hover_ax = 0.f, gz_hover_ay = 0.f;
                const ImGuiIO& gio = ImGui::GetIO();
                auto& gst = panel.imgui_state();
                {
                    // F8: world <-> local axes (BeamNG mode keeps F8 for "follow surface")
                    static bool s_f8_was = false;
                    const bool f8 = glfwGetKey(window, GLFW_KEY_F8) == GLFW_PRESS;
                    if (f8 && !s_f8_was && !bng_rt && !panel.keyboard_captured() && !gio.WantTextInput) {
                        gst.xyz_gizmo_local = !gst.xyz_gizmo_local;
                        panel.set_status(gst.xyz_gizmo_local ? omsi::ui::i18n::tr_lit("Flechas XYZ: ejes locales (rotacion del objeto)  F8")
                                                             : omsi::ui::i18n::tr_lit("Flechas XYZ: ejes del mundo  F8"));
                        ui::EditorSidePanelState e{};
                        e.save_ui_settings = true;
                        panel.imgui_merge_pending(e);
                    }
                    s_f8_was = f8;
                }
                // Shift+R: move arrows <-> rotation rings (objects: yaw/pitch/bank, splines: rot/grad/cant)
                static bool gz_rot_mode = false;
                {
                    static bool s_sr_was = false;
                    const bool sr = editor_keys_live && (GetAsyncKeyState('R') & 0x8000) != 0 &&
                                    (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0 && (GetAsyncKeyState(VK_CONTROL) & 0x8000) == 0;
                    if (sr && !s_sr_was && edit_mode != EditMode::Mesh && !panel.keyboard_captured() && !gio.WantTextInput &&
                        gst.xyz_gizmo) {
                        gz_rot_mode = !gz_rot_mode;
                        panel.set_status(gz_rot_mode ? omsi::ui::i18n::tr_lit("Gizmo: anillos de rotacion (Shift+R)") : omsi::ui::i18n::tr_lit("Gizmo: flechas XYZ (Shift+R)"));
                    }
                    s_sr_was = sr;
                }
                float gmx = 0.f, gmy = 0.f, gfw = 1.f, gfh = 1.f;
                input::cursor_to_framebuffer(window, gmx, gmy, gfw, gfh);
                const float g_to_x = (gfw > 1.f && gio.DisplaySize.x > 1.f) ? gio.DisplaySize.x / gfw : 1.f;
                const float g_to_y = (gfh > 1.f && gio.DisplaySize.y > 1.f) ? gio.DisplaySize.y / gfh : 1.f;
                float gwvp[16]{};
                camera.build_world_view_proj((gfw > 0.f && gfh > 0.f) ? gfw / gfh : 16.f / 9.f, gwvp);

                auto& gsp = panel.imgui_spline_edit();
                auto& gob = panel.imgui_object_edit();
                const bool single_sel = group_sel_obj.size() + group_sel_spl.size() <= 1;
                const bool calm = edit_mode == EditMode::None && !group_grab_active && !group_rotate_active &&
                                  !shift_s_move.active && !sco_path_edit.active && !bus_drive_active;
                const bool spl_ok = ev.tool == ui::EditorTool::Spline && selected_spline >= 0 &&
                                    static_cast<std::size_t>(selected_spline) < edit_splines.size() && gsp.valid &&
                                    gsp.id == edit_splines[static_cast<std::size_t>(selected_spline)].id;
                const bool obj_ok = ev.tool == ui::EditorTool::Object && selected_object >= 0 &&
                                    static_cast<std::size_t>(selected_object) < edit_objects.size() && gob.valid &&
                                    gob.id == edit_objects[static_cast<std::size_t>(selected_object)].id &&
                                    gob.attach_kind == ui::EditorObjectProps::AttachKind::None;
                // Splines: the arrows show only on the node the user clicked (start / middle / end), one at a time.
                static int s_node_sel = -1; // 0 start, 1 middle, 2 end
                static std::int32_t s_node_sel_id = 0;
                if (!spl_ok || gsp.id != s_node_sel_id) {
                    s_node_sel = spl_ok ? 3 : -1; // just selected (list or 3D): arrows as on a .sco until a node is clicked
                    s_node_sel_id = spl_ok ? gsp.id : 0;
                }
                // the click is kept a few frames: the click that selects the spline lands before it is selected
                static float s_pc_x = 0.f, s_pc_y = 0.f;
                static int s_pc_frame = -1000;
                if (s_gz_drag < 0 && !gio.WantCaptureMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !xyz_gizmo_hot) {
                    s_pc_x = gmx;
                    s_pc_y = gmy;
                    s_pc_frame = ImGui::GetFrameCount();
                }
                if (spl_ok && s_gz_drag < 0 && ImGui::GetFrameCount() - s_pc_frame <= 12) {
                    s_pc_frame = -1000;
                    const float gmx = s_pc_x, gmy = s_pc_y;
                    const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
                    const float ts[3] = {0.f, s.length * 0.5f, s.length};
                    int hit = -1;
                    float best = 16.f * 16.f;
                    for (int k = 0; k < 3; ++k) {
                        const auto e = spline::evaluate_spline(s, ts[k]);
                        float sx = 0.f, sy = 0.f;
                        if (!world_xy_to_screen(e.x, e.y, e.z, gfw, gfh, gwvp, sx, sy)) continue;
                        const float d2 = (sx - gmx) * (sx - gmx) + (sy - gmy) * (sy - gmy);
                        if (d2 < best) {
                            best = d2;
                            hit = k;
                        }
                    }
                    s_node_sel = hit >= 0 ? hit : 3; // 3: the spline itself (not a node) -> arrows as on a .sco
                }
                // a node picked in 3D while its spline is NOT selected (the node logic stays as it is): the gizmo works
                // on that node of its spline without selecting the spline - joint = the end of the spline ending there
                int gz_node_spl = -1, gz_node_sel = -1;
                if (!spl_ok && ev.tool == ui::EditorTool::Spline && chain_sel_handle_kind != 0 && chain_sel_handle_spline != 0 &&
                    selected_spline < 0 && selected_object < 0 && group_sel_obj.empty() && group_sel_spl.empty() &&
                    !sco_path_edit.active) {
                    std::int32_t sid = chain_sel_handle_spline;
                    int node = 1; // grad circle = the middle
                    if (chain_sel_handle_kind == 1) {
                        if (chain_sel_handle_partner != 0) {
                            sid = chain_sel_handle_start_side ? chain_sel_handle_partner : chain_sel_handle_spline;
                            node = 2;
                        } else {
                            node = chain_sel_handle_start_side ? 0 : 2;
                        }
                    }
                    for (std::size_t k = 0; k < edit_splines.size(); ++k)
                        if (edit_splines[k].id == sid) {
                            gz_node_spl = static_cast<int>(k);
                            break;
                        }
                    if (gz_node_spl >= 0) {
                        gz_node_sel = node;
                        if (!gsp.valid || gsp.id != sid) show_spline_at(static_cast<std::size_t>(gz_node_spl));
                    }
                }
                const int gz_si = spl_ok ? selected_spline : gz_node_spl;
                const bool spl_gz = spl_ok || (gz_node_spl >= 0 && gsp.valid &&
                                               gsp.id == edit_splines[static_cast<std::size_t>(gz_node_spl)].id);
                if (!spl_ok && spl_gz) s_node_sel = gz_node_sel;
                bool gz_on = gst.xyz_gizmo && single_sel && (calm || s_gz_drag >= 0) &&
                             (obj_ok || (spl_gz && (s_node_sel == 0 || s_node_sel == 3 || s_gz_drag >= 0)));
                const bool nd_base = gst.xyz_gizmo && single_sel && calm && spl_gz && (s_node_sel == 1 || s_node_sel == 2);
                if (gz_on && s_gz_drag >= 0 && (s_gz_spline != spl_gz || s_gz_id != (spl_gz ? gsp.id : gob.id)))
                    gz_on = false; // selection changed mid-drag
                float ox = 0.f, oy = 0.f, oz = 0.f;
                float axd[3][3] = {{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};
                const bool local = gst.xyz_gizmo_local;
                if (gz_on && spl_gz) {
                    const auto& s = edit_splines[static_cast<std::size_t>(gz_si)];
                    ox = s.position.x;
                    oy = s.position.y;
                    oz = s.position.z;
                    if (local) {
                        // Y = along the spline at its start, X = to its right, Z = up
                        const auto e0 = spline::evaluate_spline(s, 0.f);
                        const auto e1 = spline::evaluate_spline(s, (std::min)(0.5f, (std::max)(0.01f, s.length)));
                        float fx = e1.x - e0.x, fy = e1.y - e0.y;
                        const float fl = std::hypot(fx, fy);
                        if (fl > 1e-5f) {
                            fx /= fl;
                            fy /= fl;
                            axd[1][0] = fx;
                            axd[1][1] = fy;
                            axd[1][2] = 0.f;
                            axd[0][0] = fy;
                            axd[0][1] = -fx;
                            axd[0][2] = 0.f;
                        }
                    }
                } else if (gz_on) {
                    const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                    bool abs_z = false;
                    if (const auto sc = sco::load_sco(o.sco_path)) abs_z = sco::skip_terrain_add(*sc);
                    ox = o.position.x;
                    oy = o.position.y;
                    oz = o.position.z + (abs_z ? 0.f : sample_terrain_editor_xy(o.position.x, o.position.y));
                    if (local) {
                        // the object's own axes: rows of its rotation (yaw / pitch / bank), as the scene draws it
                        const XMMATRIX R = sco_object_base_matrix(o, 0.f, 0.f, 0.f);
                        for (int i = 0; i < 3; ++i) {
                            XMFLOAT3 a{};
                            XMStoreFloat3(&a, XMVector3Normalize(XMVector3TransformNormal(
                                                  XMVectorSet(i == 0 ? 1.f : 0.f, i == 1 ? 1.f : 0.f, i == 2 ? 1.f : 0.f, 0.f), R)));
                            if (std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z)) {
                                axd[i][0] = a.x;
                                axd[i][1] = a.y;
                                axd[i][2] = a.z;
                            }
                        }
                    }
                }
                if (gz_on && !(std::isfinite(ox) && std::isfinite(oy) && std::isfinite(oz))) gz_on = false;

                // Tile tab: hovering N/S/E/O outlines the tile that button would create (green, at ground height)
                if (gst.tile_hover && centerkachel.valid) {
                    gst.tile_hover = false;
                    const auto& tl = world.tile_layout();
                    const auto ra = map::grid_tile_rect_at(cfg.global, tl, centerkachel.gx, centerkachel.gy);
                    if (ra.resolved) {
                        auto rn = map::grid_tile_rect_at(cfg.global, tl, centerkachel.gx + gst.tile_hover_dx,
                                                         centerkachel.gy + gst.tile_hover_dy);
                        float x0 = ra.origin_x + ra.width_m * static_cast<float>(gst.tile_hover_dx);
                        float y0 = ra.origin_y + ra.height_m * static_cast<float>(gst.tile_hover_dy);
                        float w = ra.width_m, h = ra.height_m;
                        if (rn.resolved) {
                            x0 = rn.origin_x;
                            y0 = rn.origin_y;
                            w = rn.width_m;
                            h = rn.height_m;
                        }
                        x0 -= tile_ox;
                        y0 -= tile_oy;
                        const float gz = camera.target_z;
                        // edges subdivided so the parts in front of the camera still draw when a corner is behind
                        const float cx[5] = {x0, x0 + w, x0 + w, x0, x0};
                        const float cy[5] = {y0, y0, y0 + h, y0 + h, y0};
                        ImDrawList* tdl = ImGui::GetBackgroundDrawList();
                        std::vector<ImVec2> poly;
                        bool all_ok = true;
                        for (int e = 0; e < 4; ++e) {
                            constexpr int kSeg = 24;
                            float px = 0.f, py = 0.f;
                            bool pok = false;
                            for (int k = 0; k <= kSeg; ++k) {
                                const float t = static_cast<float>(k) / kSeg;
                                const float wx = cx[e] + (cx[e + 1] - cx[e]) * t, wy = cy[e] + (cy[e + 1] - cy[e]) * t;
                                float sx = 0.f, sy = 0.f;
                                const bool ok = world_xy_to_screen(wx, wy, sample_terrain_editor_xy(wx, wy) + 0.5f, gfw, gfh, gwvp, sx, sy) ||
                                                false;
                                (void)gz;
                                if (ok) {
                                    sx *= g_to_x;
                                    sy *= g_to_y;
                                    if (pok) tdl->AddLine(ImVec2(px, py), ImVec2(sx, sy), IM_COL32(120, 230, 120, 255), 3.f);
                                    if (k == 0) poly.push_back(ImVec2(sx, sy));
                                } else {
                                    all_ok = false;
                                }
                                px = sx;
                                py = sy;
                                pok = ok;
                            }
                        }
                        if (all_ok && poly.size() == 4) tdl->AddConvexPolyFilled(poly.data(), 4, IM_COL32(120, 230, 120, 50));
                        float lx = 0.f, ly = 0.f;
                        const float mx = x0 + w * 0.5f, my = y0 + h * 0.5f;
                        if (world_xy_to_screen(mx, my, sample_terrain_editor_xy(mx, my) + 2.f, gfw, gfh, gwvp, lx, ly)) {
                            char lab[64];
                            std::snprintf(lab, sizeof(lab), "Nuevo tile (%d, %d)", centerkachel.gx + gst.tile_hover_dx,
                                          centerkachel.gy + gst.tile_hover_dy);
                            const ImVec2 ts = ImGui::CalcTextSize(lab);
                            const ImVec2 lp(lx * g_to_x - ts.x * 0.5f, ly * g_to_y - ts.y * 0.5f);
                            tdl->AddRectFilled(ImVec2(lp.x - 8.f, lp.y - 4.f), ImVec2(lp.x + ts.x + 8.f, lp.y + ts.y + 4.f),
                                               IM_COL32(20, 17, 15, 200), 6.f);
                            tdl->AddText(lp, IM_COL32(160, 240, 160, 255), lab);
                        }
                    }
                }
                gst.tile_hover = false;
                // rotation rings also on a clicked middle / end node (move arrows there are the node arrows)
                const bool gz_ring_on = gz_on || (nd_base && spl_gz);
                if (gz_rot_mode) {
                    // ---- rotation rings (Shift+R). Objects: yaw (blue, around its up axis), pitch (red, around its
                    // X), bank (green, around its Y). Splines: heading ring at the start, and at each end a pitch
                    // ring (gradient 0 / 1) and a roll ring (cant 0 / 1). Drag along a ring to turn it.
                    struct Ring {
                        float c[3];
                        float n[3], u[3], v[3];
                        float r_m;
                        ImU32 col;
                        int prop; // 0 rot/yaw 1 pitch 2 bank | 10 rot 11 grad0 12 cant0 13 grad1 14 cant1
                        const char* label;
                    };
                    std::vector<Ring> rings;
                    auto norm3 = [](float* a) {
                        const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                        if (l > 1e-9f) {
                            a[0] /= l;
                            a[1] /= l;
                            a[2] /= l;
                        }
                    };
                    auto make_ring = [&](const float* c, const float* n, float r_m, ImU32 col, int prop, const char* lab) {
                        Ring rg{};
                        for (int k = 0; k < 3; ++k) {
                            rg.c[k] = c[k];
                            rg.n[k] = n[k];
                        }
                        norm3(rg.n);
                        // in-plane basis
                        float t[3] = {0.f, 0.f, 1.f};
                        if (std::fabs(rg.n[2]) > 0.9f) {
                            t[0] = 1.f;
                            t[2] = 0.f;
                        }
                        rg.u[0] = rg.n[1] * t[2] - rg.n[2] * t[1];
                        rg.u[1] = rg.n[2] * t[0] - rg.n[0] * t[2];
                        rg.u[2] = rg.n[0] * t[1] - rg.n[1] * t[0];
                        norm3(rg.u);
                        rg.v[0] = rg.n[1] * rg.u[2] - rg.n[2] * rg.u[1];
                        rg.v[1] = rg.n[2] * rg.u[0] - rg.n[0] * rg.u[2];
                        rg.v[2] = rg.n[0] * rg.u[1] - rg.n[1] * rg.u[0];
                        rg.r_m = r_m;
                        rg.col = col;
                        rg.prop = prop;
                        rg.label = lab;
                        rings.push_back(rg);
                    };
                    // metres for ~N px at a world point
                    auto px_to_m = [&](float x, float y, float z, float px) -> float {
                        float sx0, sy0, best = 0.f;
                        if (!world_xy_to_screen(x, y, z, gfw, gfh, gwvp, sx0, sy0)) return 1.f;
                        for (int i = 0; i < 3; ++i) {
                            float ux, uy;
                            if (world_xy_to_screen(x + (i == 0 ? 1.f : 0.f), y + (i == 1 ? 1.f : 0.f),
                                                   z + (i == 2 ? 1.f : 0.f), gfw, gfh, gwvp, ux, uy))
                                best = (std::max)(best, std::hypot(ux - sx0, uy - sy0));
                        }
                        return best > 1e-3f ? px / best : 1.f;
                    };
                    const float ring_px = (std::max)(70.f, gfh * 0.07f);
                    // (only with a valid selection: after an undo / redo the selection can be gone - building the
                    //  rings read edit_objects[-1] and crashed)
                    const bool ring_obj_ok = obj_ok && selected_object >= 0 &&
                                             static_cast<std::size_t>(selected_object) < edit_objects.size();
                    const auto ring_obj = [&]() {
                        map::MapObjectInst r = edit_objects[static_cast<std::size_t>(selected_object)];
                        if (const auto* a = find_attach_for_child(r.id)) r.rotation_deg.x = a->extra_rot_x, r.rotation_deg.y = a->extra_rot_y2, r.rotation_deg.z = a->extra_rot_z;
                        return r;
                    };
                    const bool ring_spl_ok = spl_gz && gz_si >= 0 &&
                                             static_cast<std::size_t>(gz_si) < edit_splines.size();
                    if (!gz_ring_on || (!ring_obj_ok && !ring_spl_ok)) {
                        // nothing to turn: rings off, any drag ends
                    } else if (ring_spl_ok) {
                        const auto& s = edit_splines[static_cast<std::size_t>(gz_si)];
                        auto frame_at = [&](float t, float* p, float* f, float* r) {
                            const auto e0 = spline::evaluate_spline(s, t);
                            const float dt = (std::min)(0.5f, (std::max)(0.01f, s.length * 0.25f));
                            const float ta = t + dt <= s.length ? t : t - dt;
                            const auto ea = spline::evaluate_spline(s, ta);
                            const auto eb = spline::evaluate_spline(s, ta + dt);
                            p[0] = e0.x;
                            p[1] = e0.y;
                            p[2] = e0.z;
                            f[0] = eb.x - ea.x;
                            f[1] = eb.y - ea.y;
                            f[2] = 0.f;
                            norm3(f);
                            r[0] = f[1];
                            r[1] = -f[0];
                            r[2] = 0.f;
                        };
                        float p0[3], f0[3], r0[3], p1[3], f1[3], r1[3];
                        frame_at(0.f, p0, f0, r0);
                        frame_at(s.length, p1, f1, r1);
                        const float up[3] = {0.f, 0.f, 1.f};
                        const float m0 = px_to_m(p0[0], p0[1], p0[2], ring_px);
                        const float m1 = px_to_m(p1[0], p1[1], p1[2], ring_px * 0.75f);
                        // rings on the node that was clicked: start = rotation / grad 0 / cant 0, end = grad 1 /
                        // cant 1, middle = rotation; the spline itself = all of them
                        if (s_node_sel == 1) {
                            float pm[3], fm[3], rm[3];
                            frame_at(s.length * 0.5f, pm, fm, rm);
                            make_ring(pm, up, px_to_m(pm[0], pm[1], pm[2], ring_px), IM_COL32(60, 120, 255, 255), 10, "Rot");
                        } else {
                            if (s_node_sel != 2) {
                                make_ring(p0, up, m0, IM_COL32(60, 120, 255, 255), 10, "Rot");
                                make_ring(p0, r0, m0 * 0.8f, IM_COL32(235, 55, 55, 255), 11, "Grad0");
                                make_ring(p0, f0, m0 * 0.62f, IM_COL32(70, 205, 70, 255), 12, "Cant0");
                            }
                            if (s_node_sel != 0) {
                                make_ring(p1, r1, m1, IM_COL32(235, 55, 55, 255), 13, "Grad1");
                                make_ring(p1, f1, m1 * 0.78f, IM_COL32(70, 205, 70, 255), 14, "Cant1");
                            }
                        }
                    } else {
                        // the object's own axes (always local for rotation); of an attached one, those of its own turn
                        const auto o = ring_obj();
                        const XMMATRIX R = sco_object_base_matrix(o, 0.f, 0.f, 0.f);
                        float ax[3][3];
                        for (int i = 0; i < 3; ++i) {
                            XMFLOAT3 a{};
                            XMStoreFloat3(&a, XMVector3Normalize(XMVector3TransformNormal(
                                                  XMVectorSet(i == 0 ? 1.f : 0.f, i == 1 ? 1.f : 0.f, i == 2 ? 1.f : 0.f, 0.f), R)));
                            ax[i][0] = a.x;
                            ax[i][1] = a.y;
                            ax[i][2] = a.z;
                        }
                        const float c[3] = {ox, oy, oz};
                        const float m = px_to_m(ox, oy, oz, ring_px);
                        make_ring(c, ax[2], m, IM_COL32(60, 120, 255, 255), 0, "Yaw");
                        make_ring(c, ax[0], m * 0.86f, IM_COL32(235, 55, 55, 255), 1, "Pitch");
                        make_ring(c, ax[1], m * 0.72f, IM_COL32(70, 205, 70, 255), 2, "Bank");
                    }
                    // projected polylines
                    constexpr int kSeg = 56;
                    std::vector<std::array<ImVec2, kSeg + 1>> poly(rings.size());
                    std::vector<std::array<bool, kSeg + 1>> pok(rings.size());
                    std::vector<ImVec2> ctr(rings.size());
                    for (std::size_t ri = 0; ri < rings.size(); ++ri) {
                        const auto& rg = rings[ri];
                        float cx_, cy_;
                        ctr[ri] = world_xy_to_screen(rg.c[0], rg.c[1], rg.c[2], gfw, gfh, gwvp, cx_, cy_) ? ImVec2(cx_, cy_)
                                                                                                         : ImVec2(-1e6f, -1e6f);
                        for (int k = 0; k <= kSeg; ++k) {
                            const float th = 6.2831853f * static_cast<float>(k) / kSeg;
                            const float cs = std::cos(th) * rg.r_m, sn = std::sin(th) * rg.r_m;
                            float sx, sy;
                            pok[ri][static_cast<std::size_t>(k)] = world_xy_to_screen(
                                rg.c[0] + rg.u[0] * cs + rg.v[0] * sn, rg.c[1] + rg.u[1] * cs + rg.v[1] * sn,
                                rg.c[2] + rg.u[2] * cs + rg.v[2] * sn, gfw, gfh, gwvp, sx, sy);
                            poly[ri][static_cast<std::size_t>(k)] = ImVec2(sx, sy);
                        }
                    }
                    static int s_rg_drag = -1;
                    static int s_rg_prop = -1;
                    static float s_rg_a0 = 0.f, s_rg_sign = 1.f, s_rg_k = 1.f;
                    static float s_rg_p0 = 0.f;
                    static ImVec2 s_rg_c{};
                    static bool s_rg_first = false;
                    static bool s_rg_spline = false;
                    int hov = -1;
                    if (s_rg_drag < 0 && !gio.WantCaptureMouse) {
                        float best = 9.f * 9.f;
                        for (std::size_t ri = 0; ri < rings.size(); ++ri)
                            for (int k = 0; k < kSeg; ++k) {
                                if (!pok[ri][static_cast<std::size_t>(k)] || !pok[ri][static_cast<std::size_t>(k + 1)]) continue;
                                const ImVec2 a = poly[ri][static_cast<std::size_t>(k)], b = poly[ri][static_cast<std::size_t>(k + 1)];
                                const float dx = b.x - a.x, dy = b.y - a.y, ll = dx * dx + dy * dy;
                                float t = ll > 1e-6f ? ((gmx - a.x) * dx + (gmy - a.y) * dy) / ll : 0.f;
                                t = (std::clamp)(t, 0.f, 1.f);
                                const float qx = a.x + dx * t - gmx, qy = a.y + dy * t - gmy, d2 = qx * qx + qy * qy;
                                if (d2 < best) {
                                    best = d2;
                                    hov = static_cast<int>(ri);
                                }
                            }
                        if (hov >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                            if (spl_gz)
                                show_spline_at(static_cast<std::size_t>(gz_si));
                            else
                                show_object_at(static_cast<std::size_t>(selected_object));
                            const auto& rg = rings[static_cast<std::size_t>(hov)];
                            s_rg_drag = hov;
                            s_rg_prop = rg.prop;
                            s_rg_spline = spl_gz;
                            s_rg_c = ctr[static_cast<std::size_t>(hov)];
                            s_rg_a0 = std::atan2(gmy - s_rg_c.y, gmx - s_rg_c.x);
                            float ex = 0.f, ey = 0.f, ez = 0.f;
                            camera.eye_position(ex, ey, ez);
                            s_rg_sign = (rg.n[0] * (ex - rg.c[0]) + rg.n[1] * (ey - rg.c[1]) + rg.n[2] * (ez - rg.c[2])) >= 0.f
                                            ? 1.f
                                            : -1.f;
                            s_rg_k = 1.f;
                            switch (rg.prop) {
                            case 0: s_rg_p0 = gob.rot; break;
                            case 1: s_rg_p0 = gob.pitch; break;
                            case 2: s_rg_p0 = gob.bank; break;
                            case 10: s_rg_p0 = gsp.rot; break;
                            case 11: s_rg_p0 = std::atan(gsp.start_grad * 0.01f); break;
                            case 12: s_rg_p0 = std::atan(gsp.cant_start * 0.01f); break;
                            case 13: s_rg_p0 = std::atan(gsp.end_grad * 0.01f); break;
                            default: s_rg_p0 = std::atan(gsp.cant_end * 0.01f); break;
                            }
                            if (rg.prop <= 2) {
                                // world degrees one prop degree turns around this ring (yaw/pitch/bank conventions)
                                const auto o = ring_obj();
                                map::MapObjectInst t = o;
                                if (rg.prop == 0) t.rotation_deg.x += 1.f;
                                else if (rg.prop == 1) t.rotation_deg.y += 1.f;
                                else t.rotation_deg.z += 1.f;
                                auto axis_of = [&](const map::MapObjectInst& m, int i) {
                                    XMFLOAT3 a{};
                                    XMStoreFloat3(&a, XMVector3TransformNormal(
                                                          XMVectorSet(i == 0 ? 1.f : 0.f, i == 1 ? 1.f : 0.f, i == 2 ? 1.f : 0.f, 0.f),
                                                          sco_object_base_matrix(m, 0.f, 0.f, 0.f)));
                                    return a;
                                };
                                const int vtest = rg.prop == 0 ? 0 : (rg.prop == 1 ? 2 : 0); // yaw: X, pitch: Z, bank: X
                                const XMFLOAT3 a0 = axis_of(o, vtest), a1 = axis_of(t, vtest);
                                const float cx_ = a0.y * a1.z - a0.z * a1.y, cy_ = a0.z * a1.x - a0.x * a1.z,
                                            cz_ = a0.x * a1.y - a0.y * a1.x;
                                const float sn = cx_ * rg.n[0] + cy_ * rg.n[1] + cz_ * rg.n[2];
                                const float cs = a0.x * a1.x + a0.y * a1.y + a0.z * a1.z;
                                const float k = std::atan2(sn, cs) * (180.f / 3.14159265f);
                                s_rg_k = std::fabs(k) > 0.05f ? k : 1.f;
                                panel.arm_object_edit_undo();
                            } else {
                                panel.arm_spline_grad_undo();
                            }
                            s_rg_first = true;
                        }
                    }
                    if (s_rg_drag >= 0) {
                        const bool held = ImGui::IsMouseDown(ImGuiMouseButton_Left);
                        const bool ending = !gz_ring_on || !held || s_rg_spline != spl_gz;
                        float da = std::atan2(gmy - s_rg_c.y, gmx - s_rg_c.x) - s_rg_a0;
                        while (da > 3.14159265f) da -= 6.2831853f;
                        while (da < -3.14159265f) da += 6.2831853f;
                        float th = -da * s_rg_sign; // radians around the ring normal (right hand)
                        if (gio.KeyCtrl) th = std::round(th / (3.14159265f / 36.f)) * (3.14159265f / 36.f); // 5 deg steps
                        if (gio.KeyShift) th *= 0.2f;
                        const float thd = th * (180.f / 3.14159265f);
                        char tip[64]{};
                        if (gz_ring_on) {
                            const int p = s_rg_prop;
                            if (p <= 2) {
                                const float v = s_rg_p0 + thd / s_rg_k;
                                if (p == 0) gob.rot = v;
                                else if (p == 1) gob.pitch = v;
                                else gob.bank = v;
                                std::snprintf(tip, sizeof(tip), "%s %.2f deg", p == 0 ? "Yaw" : p == 1 ? "Pitch" : "Bank", v);
                                ui::EditorSidePanelState e{};
                                e.apply_object = true;
                                panel.imgui_merge_pending(e);
                            } else {
                                const float lim = 1.5f; // ~86 deg
                                if (p == 10) {
                                    gsp.rot = s_rg_p0 - thd; // heading turns clockwise seen from above
                                    std::snprintf(tip, sizeof(tip), "Rot %.2f deg", gsp.rot);
                                } else {
                                    const float ang = (std::clamp)(s_rg_p0 + th, -lim, lim);
                                    const float val = (std::clamp)(std::tan(ang) * 100.f, -100.f, 100.f);
                                    if (p == 11) gsp.start_grad = val;
                                    else if (p == 12) gsp.cant_start = val;
                                    else if (p == 13) gsp.end_grad = val;
                                    else gsp.cant_end = val;
                                    std::snprintf(tip, sizeof(tip), "%s %.2f %%",
                                                  p == 11 ? "Grad0" : p == 12 ? "Cant0" : p == 13 ? "Grad1" : "Cant1", val);
                                }
                                ui::EditorSidePanelState e{};
                                e.spline_edit = gsp;
                                e.spline_edit.valid = true;
                                e.undo_before_spline = s_rg_first;
                                if (ending) e.spline_grad_preview_end = true;
                                else e.spline_grad_preview = true;
                                panel.imgui_merge_pending(e);
                            }
                            s_rg_first = false;
                            if (!ending)
                                if (ImDrawList* fg = ImGui::GetForegroundDrawList())
                                    fg->AddText(ImVec2(gmx * g_to_x + 16.f, gmy * g_to_y + 8.f), IM_COL32(255, 255, 255, 235), tip);
                        }
                        if (ending) s_rg_drag = -1;
                    }
                    xyz_gizmo_hot = gz_ring_on && (hov >= 0 || s_rg_drag >= 0);
                    if (gz_ring_on) {
                        if (ImDrawList* dl = ImGui::GetBackgroundDrawList()) {
                            for (std::size_t ri = 0; ri < rings.size(); ++ri) {
                                const bool hot = static_cast<int>(ri) == s_rg_drag || (s_rg_drag < 0 && static_cast<int>(ri) == hov);
                                const ImU32 col = hot ? IM_COL32(255, 230, 70, 255) : rings[ri].col;
                                for (int k = 0; k < kSeg; ++k) {
                                    if (!pok[ri][static_cast<std::size_t>(k)] || !pok[ri][static_cast<std::size_t>(k + 1)]) continue;
                                    const ImVec2 a(poly[ri][static_cast<std::size_t>(k)].x * g_to_x, poly[ri][static_cast<std::size_t>(k)].y * g_to_y);
                                    const ImVec2 b(poly[ri][static_cast<std::size_t>(k + 1)].x * g_to_x,
                                                   poly[ri][static_cast<std::size_t>(k + 1)].y * g_to_y);
                                    dl->AddLine(a, b, IM_COL32(0, 0, 0, 120), hot ? 5.f : 4.f);
                                    dl->AddLine(a, b, col, hot ? 3.f : 2.f);
                                }
                                if (pok[ri][kSeg / 8])
                                    dl->AddText(ImVec2(poly[ri][kSeg / 8].x * g_to_x + 4.f, poly[ri][kSeg / 8].y * g_to_y - 14.f), col,
                                                rings[ri].label);
                            }
                        }
                    }
                } else {
                float a_sx = 0.f, a_sy = 0.f;
                float b_sx[3]{}, b_sy[3]{};
                bool b_ok[3]{};
                if (gz_on && world_xy_to_screen(ox, oy, oz, gfw, gfh, gwvp, a_sx, a_sy)) {
                    // Constant on-screen size: metres per arrow from the strongest projected unit axis.
                    float px_per_m = 0.f;
                    for (int i = 0; i < 3; ++i) {
                        float ux = 0.f, uy = 0.f;
                        if (world_xy_to_screen(ox + axd[i][0], oy + axd[i][1], oz + axd[i][2], gfw, gfh, gwvp, ux, uy))
                            px_per_m = (std::max)(px_per_m, std::hypot(ux - a_sx, uy - a_sy));
                    }
                    if (px_per_m > 1.e-3f) {
                        const float len_m = (std::max)(90.f, gfh * 0.09f) / px_per_m;
                        for (int i = 0; i < 3; ++i)
                            b_ok[i] = world_xy_to_screen(ox + axd[i][0] * len_m, oy + axd[i][1] * len_m,
                                                         oz + axd[i][2] * len_m, gfw, gfh, gwvp, b_sx[i], b_sy[i]);
                        for (int i = 0; i < 3; ++i) {
                            if (!b_ok[i]) continue;
                            if (std::hypot(b_sx[i] - a_sx, b_sy[i] - a_sy) < 6.f) b_ok[i] = false; // axis toward eye
                        }
                        if (s_gz_drag < 0 && !gio.WantCaptureMouse) {
                            float best = 9.f * 9.f;
                            for (int i = 0; i < 3; ++i) {
                                if (!b_ok[i]) continue;
                                // shaft from 22% (leave the union ball / pivot clickable) to the tip
                                const float sx0 = a_sx + (b_sx[i] - a_sx) * 0.22f;
                                const float sy0 = a_sy + (b_sy[i] - a_sy) * 0.22f;
                                const float dx = b_sx[i] - sx0, dy = b_sy[i] - sy0;
                                const float ll = dx * dx + dy * dy;
                                float t = ll > 1.e-6f ? ((gmx - sx0) * dx + (gmy - sy0) * dy) / ll : 0.f;
                                t = (std::max)(0.f, (std::min)(1.f, t));
                                const float qx = sx0 + dx * t - gmx, qy = sy0 + dy * t - gmy;
                                const float d2 = qx * qx + qy * qy;
                                if (d2 < best) {
                                    best = d2;
                                    gz_hover_ax = (b_sx[i] - a_sx) / len_m; // screen px per metre
                                    gz_hover_ay = (b_sy[i] - a_sy) / len_m;
                                    gz_hover = i;
                                }
                            }
                            if (gz_hover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                                // Refresh the panel fields from the real object / spline first: the drag sends ALL
                                // fields back (apply), and a stale panel (rotated with R in 3D, undo, chain edits)
                                // used to overwrite the rotation / skew / length with old values.
                                if (spl_gz)
                                    show_spline_at(static_cast<std::size_t>(gz_si));
                                else
                                    show_object_at(static_cast<std::size_t>(selected_object));
                                s_gz_drag = gz_hover;
                                s_gz_spline = spl_gz;
                                s_gz_id = spl_gz ? gsp.id : gob.id;
                                s_gz_m0x = gmx;
                                s_gz_m0y = gmy;
                                s_gz_ax = gz_hover_ax;
                                s_gz_ay = gz_hover_ay;
                                for (int k = 0; k < 3; ++k) s_gz_dir[k] = axd[gz_hover][k];
                                if (spl_gz) {
                                    s_gz_p0[0] = gsp.x;
                                    s_gz_p0[1] = gsp.y;
                                    s_gz_p0[2] = gsp.z;
                                } else {
                                    s_gz_p0[0] = gob.x;
                                    s_gz_p0[1] = gob.y;
                                    s_gz_p0[2] = gob.z;
                                }
                                s_gz_last = 0.f;
                                s_gz_first = true;
                                s_gz_drive = spl_gz && !spl_ok && gz_hover != 2 && chain_sel_handle_kind != 0;
                                if (s_gz_drive) {
                                    node_gz_drive.x = s_gz_p0[0];
                                    node_gz_drive.y = s_gz_p0[1];
                                    node_gz_drive.z = s_gz_p0[2];
                                    node_gz_drive.active = true;
                                    node_gz_drive.start_req = true;
                                } else if (spl_gz)
                                    panel.arm_spline_grad_undo();
                                else
                                    panel.arm_object_edit_undo();
                            }
                        }
                    }
                }
                // Drag / release
                if (s_gz_drag >= 0) {
                    const bool held = ImGui::IsMouseDown(ImGuiMouseButton_Left);
                    float d = s_gz_last;
                    if (gz_on && held) {
                        const float aa = s_gz_ax * s_gz_ax + s_gz_ay * s_gz_ay;
                        if (aa > 1.e-8f) d = ((gmx - s_gz_m0x) * s_gz_ax + (gmy - s_gz_m0y) * s_gz_ay) / aa;
                        if (gio.KeyShift) d *= 0.1f; // fine
                        if (gio.KeyCtrl) d = std::round(d / 0.5f) * 0.5f; // 0.5 m snap
                    }
                    const bool changed = std::fabs(d - s_gz_last) > 1.e-5f;
                    const bool ending = !gz_on || !held;
                    if (s_gz_drive) {
                        node_gz_drive.x = s_gz_p0[0] + s_gz_dir[0] * d;
                        node_gz_drive.y = s_gz_p0[1] + s_gz_dir[1] * d;
                        node_gz_drive.z = s_gz_p0[2];
                        s_gz_last = d;
                        s_gz_first = false;
                        if (ending) {
                            lmb_was = true;
                            lmb_down_x = gmx;
                            lmb_down_y = gmy;
                            s_gz_drive = false;
                        }
                    } else
                    if (gz_on && (changed || ending || s_gz_first)) {
                        // only X / Y / Z change: every other field stays what the press read from the object
                        if (s_gz_spline) {
                            gsp.x = s_gz_p0[0] + s_gz_dir[0] * d;
                            gsp.y = s_gz_p0[1] + s_gz_dir[1] * d;
                            gsp.z = s_gz_p0[2] + s_gz_dir[2] * d;
                            ui::EditorSidePanelState e{};
                            e.spline_edit = gsp;
                            e.spline_edit.valid = true;
                            e.undo_before_spline = s_gz_first;
                            if (ending)
                                e.spline_grad_preview_end = true;
                            else
                                e.spline_grad_preview = true;
                            panel.imgui_merge_pending(e);
                        } else {
                            gob.x = s_gz_p0[0] + s_gz_dir[0] * d;
                            gob.y = s_gz_p0[1] + s_gz_dir[1] * d;
                            gob.z = s_gz_p0[2] + s_gz_dir[2] * d;
                            ui::EditorSidePanelState e{};
                            e.apply_object = true;
                            panel.imgui_merge_pending(e);
                        }
                        s_gz_first = false;
                        s_gz_last = d;
                    }
                    if (gz_on && !ending) {
                        static const char* kAx[3] = {"X", "Y", "Z"};
                        char tip[64];
                        std::snprintf(tip, sizeof(tip), "%s%s %+.3f m", kAx[s_gz_drag], local ? " local" : "", d);
                        if (ImDrawList* fg = ImGui::GetForegroundDrawList())
                            fg->AddText(ImVec2(gmx * g_to_x + 16.f, gmy * g_to_y + 8.f), IM_COL32(255, 255, 255, 235),
                                        tip);
                    }
                    if (ending) s_gz_drag = -1;
                }
                // ---- End-node arrows: the spline's END node gets its own X / Y / Z arrows (start arrows move the whole
                // spline). Y = along the end tangent -> length, Z -> end height (delta H), X = sideways -> the arc is
                // re-solved (radius + length) from the fixed start so the end lands under the cursor.
                bool nd_hot = false;
                {
                    static int s_nd_drag = -1;
                    static float s_nd_m0x = 0.f, s_nd_m0y = 0.f, s_nd_ax = 0.f, s_nd_ay = 0.f, s_nd_last = 0.f;
                    static float s_nd_dir[3] = {0.f, 0.f, 0.f}, s_nd_e0[3] = {0.f, 0.f, 0.f};
                    static ui::EditorSplineProps s_nd_p0{};
                    static std::int32_t s_nd_id = 0;
                    static bool s_nd_first = false;
                    const bool nd_on = nd_base && !gz_rot_mode && s_gz_drag < 0 && std::isfinite(ox);
                    static int s_nd_node = 2; // which node the drag started on (1 middle: moves count double)
                    int nd_hover = -1;
                    float nax[3][3]{}, nb_sx[3]{}, nb_sy[3]{}, na_sx = 0.f, na_sy = 0.f, n_len_m = 0.f;
                    bool nb_ok[3]{};
                    bool n_vis = false;
                    if (nd_on) {
                        const auto& s = edit_splines[static_cast<std::size_t>(gz_si)];
                        const float t_node = s_node_sel == 1 ? s.length * 0.5f : s.length;
                        const auto e1 = spline::evaluate_spline(s, t_node);
                        const auto e0 = spline::evaluate_spline(s, (std::max)(0.f, t_node - (std::min)(0.5f, s.length * 0.25f)));
                        const auto e_end = spline::evaluate_spline(s, s.length);
                        float fx = e1.x - e0.x, fy = e1.y - e0.y;
                        const float fl = std::hypot(fx, fy);
                        if (fl > 1e-5f && std::isfinite(e1.x) && std::isfinite(e1.y) && std::isfinite(e1.z)) {
                            fx /= fl;
                            fy /= fl;
                            const float ax_[3][3] = {{fy, -fx, 0.f}, {fx, fy, 0.f}, {0.f, 0.f, 1.f}};
                            std::memcpy(nax, ax_, sizeof(nax));
                            if (world_xy_to_screen(e1.x, e1.y, e1.z, gfw, gfh, gwvp, na_sx, na_sy)) {
                                float px_per_m = 0.f;
                                for (int i = 0; i < 3; ++i) {
                                    float ux = 0.f, uy = 0.f;
                                    if (world_xy_to_screen(e1.x + nax[i][0], e1.y + nax[i][1], e1.z + nax[i][2], gfw, gfh, gwvp, ux, uy))
                                        px_per_m = (std::max)(px_per_m, std::hypot(ux - na_sx, uy - na_sy));
                                }
                                if (px_per_m > 1.e-3f) {
                                    n_len_m = (std::max)(70.f, gfh * 0.07f) / px_per_m;
                                    for (int i = 0; i < 3; ++i) {
                                        nb_ok[i] = world_xy_to_screen(e1.x + nax[i][0] * n_len_m, e1.y + nax[i][1] * n_len_m,
                                                                      e1.z + nax[i][2] * n_len_m, gfw, gfh, gwvp, nb_sx[i], nb_sy[i]);
                                        if (nb_ok[i] && std::hypot(nb_sx[i] - na_sx, nb_sy[i] - na_sy) < 6.f) nb_ok[i] = false;
                                    }
                                    n_vis = true;
                                    if (gz_hover < 0 && !gio.WantCaptureMouse) {
                                        float best = 9.f * 9.f;
                                        for (int i = 0; i < 3; ++i) {
                                            if (!nb_ok[i]) continue;
                                            const float sx0 = na_sx + (nb_sx[i] - na_sx) * 0.22f, sy0 = na_sy + (nb_sy[i] - na_sy) * 0.22f;
                                            const float dx = nb_sx[i] - sx0, dy = nb_sy[i] - sy0, ll = dx * dx + dy * dy;
                                            float t = ll > 1.e-6f ? ((gmx - sx0) * dx + (gmy - sy0) * dy) / ll : 0.f;
                                            t = (std::max)(0.f, (std::min)(1.f, t));
                                            const float qx = sx0 + dx * t - gmx, qy = sy0 + dy * t - gmy;
                                            if (qx * qx + qy * qy < best) {
                                                best = qx * qx + qy * qy;
                                                nd_hover = i;
                                            }
                                        }
                                        if (nd_hover >= 0 && s_nd_drag < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                                            show_spline_at(static_cast<std::size_t>(gz_si));
                                            // node picked alone (spline not selected): X / Y move it as G does
                                            s_nd_drive = nd_hover != 2 && (chain_sel_handle_kind != 0 || spl_ok);
                                            if (s_nd_drive && spl_ok) {
                                                // spline selected: its middle / end node as the G node (the end joint
                                                // with the next spline, so that one follows like with G / RR)
                                                const auto& sn = edit_splines[static_cast<std::size_t>(gz_si)];
                                                chain_sel_handle_spline = sn.id;
                                                chain_sel_handle_kind = s_node_sel == 1 ? 2 : 1;
                                                chain_sel_handle_partner = s_node_sel == 1 ? 0 : sn.next_id;
                                                chain_sel_handle_start_side = false;
                                            }
                                            s_nd_drag = nd_hover;
                                            s_nd_id = gsp.id;
                                            s_nd_m0x = gmx;
                                            s_nd_m0y = gmy;
                                            s_nd_ax = (nb_sx[nd_hover] - na_sx) / n_len_m;
                                            s_nd_ay = (nb_sy[nd_hover] - na_sy) / n_len_m;
                                            for (int k = 0; k < 3; ++k) s_nd_dir[k] = nax[nd_hover][k];
                                            s_nd_e0[0] = e_end.x;
                                            s_nd_e0[1] = e_end.y;
                                            s_nd_e0[2] = e_end.z;
                                            s_nd_node = s_node_sel;
                                            s_nd_p0 = gsp;
                                            s_nd_last = 0.f;
                                            s_nd_first = true;
                                            if (s_nd_drive) {
                                                s_nd_e0[0] = e1.x; // the node itself (middle or end)
                                                s_nd_e0[1] = e1.y;
                                                s_nd_e0[2] = e1.z;
                                                node_gz_drive.x = e1.x;
                                                node_gz_drive.y = e1.y;
                                                node_gz_drive.z = e1.z;
                                                node_gz_drive.active = true;
                                                node_gz_drive.start_req = true; // G starts next frame (undo there)
                                            } else if (nd_hover != 2) {
                                                panel.arm_spline_grad_undo();
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    if (s_nd_drag >= 0) {
                        const bool held = ImGui::IsMouseDown(ImGuiMouseButton_Left);
                        const bool alive = spl_gz && gsp.id == s_nd_id;
                        float d = s_nd_last;
                        if (alive && held) {
                            const float aa = s_nd_ax * s_nd_ax + s_nd_ay * s_nd_ay;
                            if (aa > 1.e-8f) d = ((gmx - s_nd_m0x) * s_nd_ax + (gmy - s_nd_m0y) * s_nd_ay) / aa;
                            if (gio.KeyShift) d *= 0.1f;
                            if (gio.KeyCtrl) d = std::round(d / 0.5f) * 0.5f;
                        }
                        const bool ending = !alive || !held;
                        if (s_nd_drag == 2 && !s_nd_drive) {
                            // Z arrow: as Z in a node G (apply_node_delta_h): the middle node raises the belly through
                            // the gradients, the end node goes up / down with the next spline's start, the other
                            // heights stay. Absolute from the drag's start (snapshots), one undo step.
                            static map::SplineInst s_zs_p{}, s_zs_prev{}, s_zs_next{};
                            static bool s_zs_hp = false, s_zs_hn = false, s_zs_ok = false;
                            if (s_nd_first) {
                                s_zs_ok = false;
                                if (const auto* sp = find_spline_by_id(s_nd_id)) {
                                    push_undo("node_z_gizmo");
                                    s_zs_p = *sp;
                                    s_zs_hp = s_zs_hn = false;
                                    if (const auto* pv = sp->prev_id ? find_spline_by_id(sp->prev_id) : nullptr) {
                                        s_zs_prev = *pv;
                                        s_zs_hp = true;
                                    }
                                    if (const auto* nx = sp->next_id ? find_spline_by_id(sp->next_id) : nullptr) {
                                        s_zs_next = *nx;
                                        s_zs_hn = true;
                                    }
                                    s_zs_ok = true;
                                }
                            }
                            if (s_zs_ok && alive && (std::fabs(d - s_nd_last) > 1.e-5f || s_nd_first)) {
                                if (auto* sp = find_spline_by_id(s_zs_p.id)) {
                                    *sp = s_zs_p;
                                    map::SplineInst* pv = s_zs_hp ? find_spline_by_id(s_zs_prev.id) : nullptr;
                                    map::SplineInst* nx = s_zs_hn ? find_spline_by_id(s_zs_next.id) : nullptr;
                                    if (pv) *pv = s_zs_prev;
                                    if (nx) *nx = s_zs_next;
                                    const int kind = s_nd_node == 1 ? 3 : (sp->next_id ? 0 : 2);
                                    apply_node_delta_h(*sp, kind, d);
                                    remesh_spline(*sp, true);
                                    if (pv) remesh_spline(*pv, true);
                                    if (nx) remesh_spline(*nx, true);
                                    if (gz_si >= 0 && static_cast<std::size_t>(gz_si) < edit_splines.size())
                                        update_spline_panel_live(static_cast<std::size_t>(gz_si));
                                }
                                s_nd_last = d;
                            }
                            s_nd_first = false;
                        } else if (s_nd_drive) {
                            // the G move follows the point on the arrow's axis; letting go confirms it as a click
                            node_gz_drive.x = s_nd_e0[0] + s_nd_dir[0] * d;
                            node_gz_drive.y = s_nd_e0[1] + s_nd_dir[1] * d;
                            node_gz_drive.z = s_nd_e0[2];
                            s_nd_last = d;
                            s_nd_first = false;
                            if (ending) {
                                lmb_was = true; // -> next frame's release = LMB confirm of the grab
                                lmb_down_x = gmx;
                                lmb_down_y = gmy;
                                s_nd_drive = false;
                            }
                        } else
                        if (alive && (std::fabs(d - s_nd_last) > 1.e-5f || ending || s_nd_first)) {
                            ui::EditorSplineProps np = s_nd_p0;
                            const float d_end = s_nd_node == 1 ? d * 2.f : d; // the middle moves half as far as the end
                            if (s_nd_drag == 1) {
                                np.length = (std::max)(0.1f, s_nd_p0.length + d_end);
                            } else if (s_nd_drag == 2) {
                                np.use_delta_h = true;
                                np.delta_h = (s_nd_p0.use_delta_h ? s_nd_p0.delta_h : 0.f) + d_end;
                            } else {
                                // sideways: solve the circular arc from the fixed start through the moved end point
                                const auto& s = edit_splines[static_cast<std::size_t>(gz_si)];
                                auto base = s;
                                base.radius = 0.f;
                                base.length = (std::max)(0.5f, s.length);
                                const auto b0 = spline::evaluate_spline(base, 0.f);
                                const auto b1 = spline::evaluate_spline(base, (std::min)(0.5f, base.length));
                                float hx = b1.x - b0.x, hy = b1.y - b0.y;
                                const float hl = std::hypot(hx, hy);
                                const float tx = s_nd_e0[0] + s_nd_dir[0] * d_end, ty = s_nd_e0[1] + s_nd_dir[1] * d_end;
                                if (hl > 1e-5f) {
                                    hx /= hl;
                                    hy /= hl;
                                    const float rx = tx - b0.x, ry = ty - b0.y;
                                    const float lx = rx * hx + ry * hy;
                                    const float ly = rx * hy - ry * hx; // + = to the right
                                    if (std::fabs(ly) < 1e-3f) {
                                        np.radius = 0.f;
                                        np.length = (std::max)(0.1f, lx);
                                    } else {
                                        const float r = (lx * lx + ly * ly) / (2.f * std::fabs(ly));
                                        const float th = 2.f * std::atan2(std::fabs(ly), lx);
                                        const float len = (std::max)(0.1f, r * th);
                                        float best_d = 1e30f;
                                        for (const float sg : {1.f, -1.f}) {
                                            auto c = s;
                                            c.radius = sg * r;
                                            c.length = len;
                                            const auto ce = spline::evaluate_spline(c, len);
                                            const float dd = std::hypot(ce.x - tx, ce.y - ty);
                                            if (std::isfinite(dd) && dd < best_d) {
                                                best_d = dd;
                                                np.radius = sg * r;
                                                np.length = len;
                                            }
                                        }
                                    }
                                }
                            }
                            gsp = np;
                            ui::EditorSidePanelState e{};
                            e.spline_edit = gsp;
                            e.spline_edit.valid = true;
                            e.undo_before_spline = s_nd_first;
                            if (ending)
                                e.spline_grad_preview_end = true;
                            else
                                e.spline_grad_preview = true;
                            panel.imgui_merge_pending(e);
                            s_nd_first = false;
                            s_nd_last = d;
                        }
                        if (alive && !ending) {
                            static const char* kNd[3] = {"curva", "largo", "altura"};
                            char tip[64];
                            std::snprintf(tip, sizeof(tip), "%s: %s %+.3f m", s_nd_node == 1 ? omsi::ui::i18n::tr_lit("nodo medio") : omsi::ui::i18n::tr_lit("nodo final"),
                                          kNd[s_nd_drag], d);
                            if (ImDrawList* fg = ImGui::GetForegroundDrawList())
                                fg->AddText(ImVec2(gmx * g_to_x + 16.f, gmy * g_to_y + 8.f), IM_COL32(255, 255, 255, 235), tip);
                        }
                        if (ending) s_nd_drag = -1;
                    }
                    nd_hot = (nd_on && nd_hover >= 0) || s_nd_drag >= 0;
                    if (n_vis) {
                        if (ImDrawList* dl = ImGui::GetBackgroundDrawList()) {
                            static const ImU32 kCol[3] = {IM_COL32(235, 55, 55, 230), IM_COL32(70, 205, 70, 230),
                                                          IM_COL32(60, 120, 255, 230)};
                            const ImVec2 a(na_sx * g_to_x, na_sy * g_to_y);
                            for (int i = 0; i < 3; ++i) {
                                if (!nb_ok[i]) continue;
                                const bool hot = s_nd_drag == i || (s_nd_drag < 0 && nd_hover == i);
                                const ImU32 col = hot ? IM_COL32(255, 230, 70, 255) : kCol[i];
                                const ImVec2 b(nb_sx[i] * g_to_x, nb_sy[i] * g_to_y);
                                float ux = b.x - a.x, uy = b.y - a.y;
                                const float ul = std::hypot(ux, uy);
                                if (ul < 1.f) continue;
                                ux /= ul;
                                uy /= ul;
                                const float head = (std::min)(13.f, ul * 0.32f);
                                const ImVec2 base(b.x - ux * head, b.y - uy * head);
                                dl->AddLine(a, base, IM_COL32(0, 0, 0, 130), hot ? 5.f : 4.f);
                                dl->AddLine(a, base, col, hot ? 3.f : 2.f);
                                const ImVec2 w1(base.x - uy * head * 0.45f, base.y + ux * head * 0.45f);
                                const ImVec2 w2(base.x + uy * head * 0.45f, base.y - ux * head * 0.45f);
                                dl->AddTriangleFilled(b, w1, w2, col);
                            }
                            dl->AddCircleFilled(a, 4.f, IM_COL32(255, 255, 255, 220), 12);
                            dl->AddCircle(a, 4.f, IM_COL32(0, 0, 0, 180), 12, 1.f);
                            dl->AddText(ImVec2(a.x + 8.f, a.y + 6.f), IM_COL32(255, 255, 255, 160),
                                        s_node_sel == 1 ? omsi::ui::i18n::tr_lit("nodo medio") : omsi::ui::i18n::tr_lit("nodo final"));
                        }
                    }
                }
                xyz_gizmo_hot = gz_on && (gz_hover >= 0 || s_gz_drag >= 0);
                xyz_gizmo_hot = xyz_gizmo_hot || nd_hot;
                // a node arrow's G move ended (confirmed by the release, or cancelled): back to the mouse
                if (node_gz_drive.active && !node_gz_drive.start_req && !s_nd_drive && !s_gz_drive &&
                    edit_mode != EditMode::Grab)
                    node_gz_drive.active = false;
                if (gz_on) {
                    if (ImDrawList* dl = ImGui::GetBackgroundDrawList()) {
                        static const ImU32 kCol[3] = {IM_COL32(235, 55, 55, 255), IM_COL32(70, 205, 70, 255),
                                                      IM_COL32(60, 120, 255, 255)};
                        static const char* kLab[3] = {"X", "Y", "Z"};
                        const ImVec2 a(a_sx * g_to_x, a_sy * g_to_y);
                        for (int i = 0; i < 3; ++i) {
                            if (!b_ok[i]) continue;
                            const bool hot = (s_gz_drag == i) || (s_gz_drag < 0 && gz_hover == i);
                            const ImU32 col = hot ? IM_COL32(255, 230, 70, 255) : kCol[i];
                            const ImVec2 b(b_sx[i] * g_to_x, b_sy[i] * g_to_y);
                            float ux = b.x - a.x, uy = b.y - a.y;
                            const float ul = std::hypot(ux, uy);
                            if (ul < 1.f) continue;
                            ux /= ul;
                            uy /= ul;
                            const float head = (std::min)(16.f, ul * 0.35f);
                            const ImVec2 base(b.x - ux * head, b.y - uy * head);
                            dl->AddLine(a, base, IM_COL32(0, 0, 0, 140), hot ? 6.f : 5.f);
                            dl->AddLine(a, base, col, hot ? 4.f : 3.f);
                            const ImVec2 w1(base.x - uy * head * 0.45f, base.y + ux * head * 0.45f);
                            const ImVec2 w2(base.x + uy * head * 0.45f, base.y - ux * head * 0.45f);
                            dl->AddTriangleFilled(b, w1, w2, col);
                            dl->AddTriangle(b, w1, w2, IM_COL32(0, 0, 0, 160), 1.f);
                            dl->AddText(ImVec2(b.x + ux * 6.f - 4.f, b.y + uy * 6.f - 7.f), col, kLab[i]);
                        }
                        dl->AddCircleFilled(a, 4.f, local ? IM_COL32(255, 200, 80, 240) : IM_COL32(255, 255, 255, 230), 12);
                        dl->AddCircle(a, 4.f, IM_COL32(0, 0, 0, 180), 12, 1.f);
                        dl->AddText(ImVec2(a.x + 8.f, a.y + 6.f), IM_COL32(255, 255, 255, 170), omsi::ui::i18n::tr_lit(local ? "Local" : "Mundo"));
                    }
                }
                } // arrows (not rotation rings)
            }
            {
                auto _w_panels = main_watchdog.phase("imgui.place_and_filter_ui");
                place_fx.enabled = panel.imgui_state().place_feedback;
                {
                    const std::string& pack = panel.imgui_state().sfx_pack;
                    if (pack != editor_sfx.pack()) editor_sfx.set_pack(pack.empty() ? "blocky" : pack);
                    editor_sfx.set_enabled(panel.imgui_state().place_feedback);
                    {
                        static const void* s_ui_hook_for = nullptr; // (they look at this renderer: another map has another)
                        if (s_ui_hook_for != &renderer) {
                            s_ui_hook_for = &renderer;
                            ui::set_ui_auto_hooks([&](const std::filesystem::path& p) { renderer.set_pending_screenshot(p); },
                                                  [&] { glfwSetWindowShouldClose(window, GLFW_TRUE); });
                            ui::set_ui_sound_hook([&](int ev) {
                                if (play_shared.phone_over) return; // (the phone has its own)
                                // a soft tick for controls, a lower one for menus / popups opening
                                // (UI sounds have their own switch: the placement sounds' one does not mute them)
                                const bool was = editor_sfx.enabled();
                                editor_sfx.set_enabled(true);
                                editor_sfx.play(editor::SfxCue::UiClick, 0.f, ev == 1 ? 0.82f : 1.f, ev == 1 ? 0.55f : 0.7f);
                                editor_sfx.set_enabled(was);
                            });
                        }
                        ui::set_ui_polish(panel.imgui_state().ui_animations, panel.imgui_state().ui_sounds);
                    }
                    editor_sfx.set_volume(panel.imgui_state().place_feedback_volume / 100.f);
                }
                {
                    auto& pg = panel.imgui_state().gfx;
                    const ImGuiIO& pio = ImGui::GetIO();
                    bool pchg = false;
                    if (pio.KeyCtrl && pio.KeyShift && !pio.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_O, false)) {
                        pg.perf_panel = pg.perf_panel ? 0 : 1;
                        pchg = true;
                    }
                    if (!play_shared.photo) pchg |= minimap_frame();
                    ui::discord::frame(pg.discord, bus_drive_active ? ui::discord::Doing::Driving : coop_walk_active ? ui::discord::Doing::Walking : ui::discord::Doing::Editing);
                    const auto pt = renderer.last_gpu_timing();
                    ui::PerfFrame pf;
                    pf.gpu_ms = pt.gpu_total_ms;
                    pf.cpu_ms = (std::max)(0.0, frame_profiler.fps.last_frame_ms() - pt.cpu_wait_fence_ms - pt.cpu_present_ms);
                    pchg |= ui::draw_perf_panel(pg.perf_panel, pf, [](void*) {
                        ui::PerfFacts pfacts;
                        const auto pm = gfx::dx12::texture_memory();
                        pfacts.vram_used_mb = pm.used_mb;
                        pfacts.vram_budget_mb = pm.budget_mb;
                        static const std::string s_name = ui::graphics_card::info().name;
                        pfacts.card = s_name;
                        return pfacts;
                    }, nullptr);
                    if (pchg) {
                        panel.collect_ui_settings(editor_ui_settings);
                        persist_ui_settings();
                    }
                    omsi::log::set_off(pg.no_log);
                    frame_profiler.write_file(!pg.no_log);
                }
                {
                    ai_bus_list_window();
                    // the camera to a timetable bus not on the map yet (Buses IA > Seguir / Conducir): teleported, so
                    // the streaming loads its tiles and paths and the bus can be put there
                    if (ai_goto_request) {
                        map::EntryPoint ep{};
                        ep.position.x = (*ai_goto_request)[0] + tile_ox;
                        ep.position.y = (*ai_goto_request)[1] + tile_oy;
                        ep.position.z = camera.target_z;
                        ep.position_local = ep.position;
                        ep.rotation_quat.w = 1.f;
                        ep.name = omsi::ui::i18n::tr_lit("bus IA");
                        teleport_camera_to_entrypoint(ep, "ai_bus_list");
                        ai_goto_request.reset();
                    }
                    // World sound: in Opciones del editor > Sonido (set_options_sound_section, setup_06); the
                    // floating "Sonido 3D" window overlapped the panel and the other windows.
                }
                place_fx.tick(ImGui::GetIO().DeltaTime);
                {
                    float pmx = 0.f, pmy = 0.f, pfw = 1.f, pfh = 1.f;
                    input::cursor_to_framebuffer(window, pmx, pmy, pfw, pfh);
                    const float aspect = (pfw > 0.f && pfh > 0.f) ? pfw / pfh : 16.f / 9.f;
                    float wvp[16]{};
                    camera.build_world_view_proj(aspect, wvp);
                    place_fx.draw_imgui([&](float wx, float wy, float wz, float& sx, float& sy) {
                        return world_to_screen(wx, wy, wz, 0.f, 0.f, pfw, pfh, wvp, sx, sy);
                    });
                    // Only while a place bounce runs (and one frame after, to restore scale 1): the walk
                    // over every scene place asking bounce_scale() cost ~0.8 ms/frame at 1 GHz for nothing.
                    static std::unordered_set<std::int32_t> s_bounced;
                    bool bouncing = false;
                    for (const auto& e : place_fx.events()) {
                        if (e.kind != omsi::editor::PlaceFxKind::PlaceBounce || e.object_id == 0) continue;
                        bouncing = true;
                        s_bounced.insert(e.object_id);
                    }
                    const bool restore_pass = !bouncing && !s_bounced.empty();
                    static std::remove_reference_t<decltype(scene_places)> s_no_places;
                    for (auto& sp : s_bounced.empty() ? s_no_places : scene_places) {
                        if (!sp.alive || sp.object_id == 0 || !sp.has_base_world) continue;
                        if (!s_bounced.count(sp.object_id)) continue;
                        const float s = restore_pass ? 1.f : place_fx.bounce_scale(sp.object_id);
                        using namespace DirectX;
                        const XMMATRIX base = XMLoadFloat4x4(&sp.base_world);
                        const XMMATRIX bounce_world = XMMatrixScaling(s, s, s) * base;
                        XMFLOAT4X4 wt{};
                        XMStoreFloat4x4(&wt, XMMatrixTranspose(bounce_world));
                        renderer.set_chunk_world_matrix(sp.chunk, reinterpret_cast<const float*>(&wt));
                    }
                    if (restore_pass) s_bounced.clear();
                }
#include "modules/mod_sel_filter_ui.inc.cpp"
                // The AI car picked with a click: what it is, where, how fast; delete it (it is taken off the
                // road) or look at it. Its meshes are highlighted while selected.
                {
                    static std::uint64_t s_hl_id = 0;
                    static std::vector<std::size_t> s_hl_chunks;
                    auto clear_hl = [&]() {
                        for (const auto ch : s_hl_chunks)
                            if (ch < renderer.chunk_count()) renderer.set_chunk_highlight(ch, 0.f, 1.f, 1.f, 1.f);
                        s_hl_chunks.clear();
                        s_hl_id = 0;
                    };
                    int ai_i = -1;
                    // (a tick of the traffic still under way - one that reads a vehicle from the disk takes up to
                    //  seconds - is not waited for: the card keeps its last lines meanwhile)
                    struct AiCard {
                        std::uint64_t id = 0;
                        char part[1024]{};
                        float m16[16]{}, kmh = 0.f, rush = 0.f;
                        int ride = 0;
                        float who[6]{}; // oo_traffic_car_driver
                        bool driven = false;
                        int errand = 0, on_errand[2]{}; // oo_traffic_car_errand: late, there
                    };
                    static AiCard s_card;
                    static std::uint64_t s_card_remove = 0; // (taken off the road between two ticks)
                    if (s_card_remove && ai_traffic && ai_tick.settled(1.0)) {
                        oo_traffic_remove_car(ai_traffic, s_card_remove);
                        s_card_remove = 0;
                    }
                    const bool ai_resting = ai_selected_id == 0 || ai_tick.settled(1.0);
                    if (ai_resting && ai_selected_id != 0 && ai_traffic) {
                        const int n = oo_traffic_car_count(ai_traffic);
                        for (int i = 0; i < n && ai_i < 0; ++i) {
                            std::uint64_t id = 0;
                            int mc = 0;
                            if (oo_traffic_car(ai_traffic, i, &id, &mc) && id == ai_selected_id) ai_i = i;
                        }
                    }
                    const auto car_it = ai_traffic_cars.find(ai_selected_id);
                    if (ai_resting && ai_i >= 0) {
                        s_card.id = ai_selected_id;
                        s_card.part[0] = 0;
                        oo_traffic_car_part_file(ai_traffic, ai_i, 0, s_card.part, sizeof(s_card.part));
                        oo_traffic_car_mesh_world(ai_traffic, ai_i, 0, s_card.m16);
                        s_card.kmh = std::fabs(oo_traffic_car_var(ai_traffic, ai_i, "Velocity", 0.f));
                        s_card.ride = oo_traffic_car_rider(ai_traffic, ai_selected_id, &s_card.rush);
                        s_card.driven = oo_traffic_car_driver(ai_traffic, ai_selected_id, s_card.who) != 0;
                        s_card.errand = oo_traffic_car_errand(ai_traffic, ai_selected_id, s_card.on_errand);
                    }
                    if (ai_selected_id == 0 || (ai_resting && ai_i < 0) || car_it == ai_traffic_cars.end()) {
                        if (ai_selected_id != 0) ai_selected_id = 0; // (gone: off the road / out of range)
                        if (s_hl_id != 0) clear_hl();
                    } else if (s_card.id == ai_selected_id) { // (drawn in every picture: it blinked while a tick ran)
                        if (s_hl_id != ai_selected_id) {
                            clear_hl();
                            s_hl_id = ai_selected_id;
                            for (const auto ch : car_it->second.chunks)
                                if (ch != kNoChunk) s_hl_chunks.push_back(ch);
                        }
                        // (no tint while the camera follows it: the selection was only to pick it)
                        if (ai_follow_id != ai_selected_id)
                            for (const auto ch : s_hl_chunks) renderer.set_chunk_highlight(ch, 0.35f, 1.f, 0.85f, 0.2f);
                        const auto& part = s_card.part;
                        const auto& m16 = s_card.m16;
                        const float kmh = s_card.kmh;
                        float cex = 0.f, cey = 0.f, cez = 0.f;
                        camera.eye_position(cex, cey, cez);
                        const float dist = std::sqrt((m16[12] - cex) * (m16[12] - cex) + (m16[13] - cey) * (m16[13] - cey));
                        ui::float_slot_begin("ai_car", 40); // docked with the other small windows
                        ImGui::SetNextWindowBgAlpha(0.92f);
                        bool open = true;
                        const bool ai_win_drawn = ImGui::Begin(omsi::ui::i18n::tr_lit("Auto IA###ai_car_win"), &open,
                                                               ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize);
                        ui::float_slot_end();
                        if (ai_win_drawn) {
                            const std::string pf = omsi::path_text(std::filesystem::u8path(part).filename());

                            ImGui::Text(omsi::ui::i18n::tr_lit("Tipo: %s"), pf.c_str());
                            ImGui::Text(omsi::ui::i18n::tr_lit("Id: %llu   Mallas: %zu"), static_cast<unsigned long long>(ai_selected_id),
                                        car_it->second.chunks.size());
                            ImGui::Text(omsi::ui::i18n::tr_lit("Velocidad: %.0f km/h"), kmh);
                            ImGui::Text(omsi::ui::i18n::tr_lit("Posicion: %.1f, %.1f, %.1f  (a %.0f m)"), m16[12], m16[13], m16[14], dist);
                            const float rush = s_card.rush;
                            if (const int ride = s_card.ride; ride > 0) {
                                const char* kRide[] = {"", omsi::ui::i18n::tr_lit("Moto"), omsi::ui::i18n::tr_lit("Scooter"), omsi::ui::i18n::tr_lit("Bicicleta")};
                                ImGui::Text("%s, %s", kRide[ride < 4 ? ride : 0], rush > 0.66f ? omsi::ui::i18n::tr_lit("apurado") : rush > 0.33f ? omsi::ui::i18n::tr_lit("normal") : omsi::ui::i18n::tr_lit("tranquilo"));
                            }
                            if (s_card.driven) { // (what stands out of the five traits)
                                const char* kLess[5] = {omsi::ui::i18n::tr_lit("impaciente"), omsi::ui::i18n::tr_lit("sin apuro"), omsi::ui::i18n::tr_lit("poco amable"),
                                                        omsi::ui::i18n::tr_lit("distraído"), omsi::ui::i18n::tr_lit("prudente")};
                                const char* kMore[5] = {omsi::ui::i18n::tr_lit("paciente"), omsi::ui::i18n::tr_lit("apurado"), omsi::ui::i18n::tr_lit("amable"),
                                                        omsi::ui::i18n::tr_lit("atento"), omsi::ui::i18n::tr_lit("audaz")};
                                std::string who;
                                for (int k = 0; k < 5; ++k)
                                    if (s_card.who[k] < 0.32f || s_card.who[k] > 0.68f) who += (who.empty() ? "" : ", ") + std::string(s_card.who[k] < 0.5f ? kLess[k] : kMore[k]);
                                if (who.empty()) who = omsi::ui::i18n::tr_lit("como cualquiera");
                                ImGui::TextWrapped(omsi::ui::i18n::tr_lit("Conductor: %s"), who.c_str());
                                if (s_card.errand > 0 && s_card.errand < 14) {
                                    const char* kFor[14] = {"", omsi::ui::i18n::tr_lit("Va al trabajo"), omsi::ui::i18n::tr_lit("Vuelve a su casa"),
                                                           omsi::ui::i18n::tr_lit("Va a la escuela"), omsi::ui::i18n::tr_lit("Va de compras"),
                                                           omsi::ui::i18n::tr_lit("Hace repartos"), omsi::ui::i18n::tr_lit("Busca pasajeros"),
                                                           omsi::ui::i18n::tr_lit("Sale a pasear"), omsi::ui::i18n::tr_lit("Pinchó una rueda: busca dónde parar"),
                                                           omsi::ui::i18n::tr_lit("Cambia una rueda"), omsi::ui::i18n::tr_lit("Espera el auxilio"),
                                                           omsi::ui::i18n::tr_lit("Va a ayudar a un auto pinchado"),
                                                           omsi::ui::i18n::tr_lit("Lleva un auto a remolque"), omsi::ui::i18n::tr_lit("Va a remolque de una grúa")};
                                    ImGui::Text("%s%s", kFor[s_card.errand],
                                                s_card.on_errand[1] ? omsi::ui::i18n::tr_lit(" (ya llegó)") : s_card.on_errand[0] ? omsi::ui::i18n::tr_lit(" (llega tarde)") : "");
                                }
                                if (s_card.who[5] > 0.6f) ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Harto de esperar"));
                            }
                            ImGui::TextDisabled("%s", part);
                            // what it does now (openOMSI AiState / BusService), asked every half second
                            {
                                static OoCarState s_st{};
                                static std::uint64_t s_st_id = 0;
                                static double s_st_t = -1.0;
                                static bool s_st_ok = false;
                                const double tnow = glfwGetTime();
                                if (ai_resting && (s_st_id != ai_selected_id || tnow - s_st_t > 0.5)) {
                                    // its decisions in the log: lane, exits, plan, route, holds - once on the click
                                    // and again whenever they change (one car, twice a second)
                                    static std::string s_expl_last;
                                    char expl[2048];
                                    if (oo_traffic_car_explain(ai_traffic, ai_selected_id, expl, sizeof(expl))) {
                                        std::string e(expl);
                                        // (the speed / standing time change all the time: compared without them)
                                        const auto cut = e.find(" | v ");
                                        const std::string key = std::to_string(ai_selected_id) + (cut == std::string::npos ? e : e.substr(0, cut));
                                        if (key != s_expl_last) {
                                            s_expl_last = key;
                                            log::info("ai car " + std::to_string(ai_selected_id) + ": " + e);
                                        }
                                    }
                                    s_st_id = ai_selected_id;
                                    s_st_t = tnow;
                                    s_st_ok = oo_traffic_car_state(ai_traffic, ai_selected_id, &s_st) != 0;
                                }
                                if (s_st_ok && s_st_id == ai_selected_id) {
                                    const char* kAct[] = {"circulando", "acelerando", "frenando", omsi::ui::i18n::tr_lit("en cola"),
                                                                 omsi::ui::i18n::tr_lit("semaforo en rojo"), omsi::ui::i18n::tr_lit("cediendo el paso"), omsi::ui::i18n::tr_lit("en la parada"),
                                                                 "saliendo / estacionando", omsi::ui::i18n::tr_lit("fin del camino"),
                                                                 omsi::ui::i18n::tr_lit("esperando sitio a la salida"), "detenido",
                                                                 omsi::ui::i18n::tr_lit("dejando pasar a un vehiculo de emergencia"),
                                                                 omsi::ui::i18n::tr_lit("estacionado"), omsi::ui::i18n::tr_lit("en doble fila"),
                                                                 omsi::ui::i18n::tr_lit("en una emergencia, con sirena"),
                                                                 omsi::ui::i18n::tr_lit("buscando lugar para estacionar")};
                                    const int a = s_st.action >= 0 && s_st.action < 16 ? s_st.action : 0;
                                    const ImVec4 col = a == 2 || a == 4 ? ImVec4(1.f, 0.45f, 0.35f, 1.f)
                                                       : a == 1           ? ImVec4(0.45f, 1.f, 0.5f, 1.f)
                                                       : a >= 3           ? ImVec4(1.f, 0.85f, 0.3f, 1.f)
                                                                          : ImVec4(0.85f, 0.85f, 0.85f, 1.f);
                                    ImGui::TextColored(col, omsi::ui::i18n::tr_lit("Accion: %s"), kAct[a]);
                                    if (s_st.stopped_s > 0.5f) {
                                        ImGui::SameLine();
                                        ImGui::TextDisabled(omsi::ui::i18n::tr_lit("(parado %.0f s)"), s_st.stopped_s);
                                    }
                                    if (s_st.why[0])
                                        ImGui::TextDisabled(omsi::ui::i18n::tr_lit("Lo frena: %s a %.0f m%s"), s_st.why, s_st.why_dist,
                                                            s_st.waits_on ? omsi::ui::i18n::tr_lit("  (espera a otro vehiculo)") : "");
                                    if (s_st.phase[0]) ImGui::Text(omsi::ui::i18n::tr_lit("Servicio: %s"), s_st.phase);
                                }
                            }
                            // LOD -> model -> textures of each part of its type (only the first LOD is on the GPU)
                            if (ImGui::TreeNode(omsi::ui::i18n::tr_lit("Modelo (LOD / mallas / texturas)"))) {
                                for (const std::string& of : car_it->second.parts) {
                                    const std::string key = ai_traffic_lower(of);
                                    const auto pit = ai_traffic_protos.find(key);
                                    if (pit == ai_traffic_protos.end()) continue;
                                    const auto& pr = pit->second;
                                    if (!ImGui::TreeNode(pr.name.c_str(), omsi::ui::i18n::tr_lit("%s (%zu mallas en GPU)"), pr.name.c_str(), pr.all.size()))
                                        continue;
                                    if (pr.model && pr.model->has_value()) {
                                        const auto& md = **pr.model;
                                        ImGui::TextDisabled("%s", omsi::path_text(md.cfg_path.filename()).c_str());
                                        const auto* prim = omsi::model_cfg::primary_lod(md);
                                        for (std::size_t li = 0; li < md.lods.size(); ++li) {
                                            const auto& lod = md.lods[li];
                                            const bool loaded = &lod == prim;
                                            ImGui::PushID(static_cast<int>(li));
                                            if (ImGui::TreeNode("lod", omsi::ui::i18n::tr_lit("LOD %zu  (screensize %.2f)  %zu mallas  %s"), li,
                                                                lod.distance, lod.meshes.size(), loaded ? omsi::ui::i18n::tr_lit("[CARGADO]") : "")) {
                                                for (std::size_t mi = 0; mi < lod.meshes.size(); ++mi) {
                                                    const auto& me = lod.meshes[mi];
                                                    if (me.mesh_file.empty()) continue;
                                                    ImGui::PushID(static_cast<int>(mi));
                                                    if (ImGui::TreeNode("m", omsi::ui::i18n::tr_lit("%s (%zu texturas)"), me.mesh_file.c_str(), me.materials.size())) {
                                                        for (const auto& mt : me.materials)
                                                            ImGui::BulletText("%s%s", mt.diffuse_texture.c_str(),
                                                                              mt.is_matl_change ? "  (matl_change)" : "");
                                                        ImGui::TreePop();
                                                    }
                                                    ImGui::PopID();
                                                }
                                                ImGui::TreePop();
                                            }
                                            ImGui::PopID();
                                        }
                                    } else {
                                        ImGui::TextDisabled(pr.state == -1 ? omsi::ui::i18n::tr_lit("no se pudo leer") : omsi::ui::i18n::tr_lit("leyendo..."));
                                    }
                                    ImGui::TreePop();
                                }
                                ImGui::TreePop();
                            }
                            if (ImGui::Button(omsi::ui::i18n::tr_lit("Borrar auto"))) {
                                s_card_remove = ai_selected_id;
                                if (ai_selected_id == ai_picked_id) ai_picked_id = 0; // (deleted by hand: not put again)
                                panel.set_status(omsi::ui::i18n::tr_lit("Auto IA borrado"));
                                open = false;
                            }
                            ImGui::SameLine();
                            // its vehicle folder in Explorer, the .ovh / .bus selected
                            if (ImGui::Button(omsi::ui::i18n::tr_lit("Abrir carpeta")) && part[0]) {
                                std::string err;
                                const HWND owner = panel.hwnd() ? panel.hwnd() : glfwGetWin32Window(window);
                                if (win32::shell_open_folder_select_file(std::filesystem::u8path(part), owner, &err))
                                    panel.set_status(omsi::ui::i18n::tr_lit("Carpeta: ") + omsi::path_text(std::filesystem::u8path(part).parent_path().filename()));
                                else
                                    panel.set_status(omsi::ui::i18n::tr_lit("Error carpeta: ") + err);
                            }
                            ImGui::SameLine();
                            if (ImGui::Button(ai_follow_id == ai_selected_id ? omsi::ui::i18n::tr_lit("Dejar de seguir") : omsi::ui::i18n::tr_lit("Seguir"))) {
                                if (ai_follow_id == ai_selected_id) ai_follow_stop();
                                else ai_follow_start(ai_selected_id);
                            }
                            if (ai_follow_id == ai_selected_id) ai_follow_cam_buttons();
                            if (ImGui::CollapsingHeader(omsi::ui::i18n::tr_lit("Opciones del tráfico"))) ai_life_options();
                        }
                        ImGui::End();
                        if (!open) {
                            ai_selected_id = 0;
                            clear_hl();
                        } else if (!ImGui::GetIO().WantCaptureKeyboard && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
                            s_card_remove = ai_selected_id;
                            if (ai_selected_id == ai_picked_id) ai_picked_id = 0; // (deleted by hand: not put again)
                            panel.set_status(omsi::ui::i18n::tr_lit("Auto IA borrado"));
                            ai_selected_id = 0;
                            clear_hl();
                        }
                    }
                }
                // Feditor update: looked up once at start-up (GitHub releases); a newer release asks to update
                {
                    static bool s_upd_started = false;
                    if (!s_upd_started) {
                        s_upd_started = true;
                        omsi::updater::start_check();
                    }
                    using omsi::updater::State;
                    // (FEDITOR_UPDATE_AUTO=1: accept by itself - for testing the update path)
                    static const bool s_upd_auto = [] {
                        const char* e = std::getenv("FEDITOR_UPDATE_AUTO");
                        return e && *e == '1';
                    }();
                    static bool s_upd_now = false; // the user asked for it: put in place as soon as it is here
                    static double s_upd_ask = 0.0;
                    if (const double t = glfwGetTime(); t > s_upd_ask) s_upd_ask = t + 60.0, omsi::updater::check_again();
                    if (s_upd_auto) s_upd_now = true;
                    auto us = omsi::updater::status();
                    if (us.state == State::Available && !omsi::updater::dismissed() && (s_upd_auto || omsi::updater::downloads_alone())) {
                        omsi::updater::start_download_and_install();
                        us = omsi::updater::status();
                    }
                    if (s_upd_now && us.state == State::ReadyToRestart) {
                        s_upd_now = false;
                        if (omsi::updater::launch_installer()) {
                            panel.set_status(omsi::ui::i18n::tr_lit("Actualizando Feditor: se reabre en unos segundos"));
                            glfwSetWindowShouldClose(window, GLFW_TRUE);
                        }
                    }
                    // One that came out with the editor open: told in a corner, out of the way, and it can wait (at the next start
                    // it is asked for anyway). Downloaded by itself it says nothing until it is ready.
                    const bool show = !omsi::updater::dismissed() && !bus_drive_active &&
                                      (us.state == State::Available || (us.state == State::Downloading && s_upd_now) ||
                                       us.state == State::ReadyToRestart || (us.state == State::Failed && !us.latest.empty()));
                    if (show) {
                        const ImGuiViewport* vp = ImGui::GetMainViewport();
                        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x - 16.f, vp->Pos.y + vp->Size.y - 46.f), ImGuiCond_Always, ImVec2(1.f, 1.f));
                        ImGui::SetNextWindowBgAlpha(0.97f);
                        if (ImGui::Begin(omsi::ui::i18n::tr_lit("Actualizacion de Feditor###feditor_update"), nullptr,
                                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                                             ImGuiWindowFlags_NoSavedSettings)) {
                            ImGui::Text(omsi::ui::i18n::tr_lit("Hay una version nueva de Feditor: %s  (tenes %s)"), us.latest.c_str(),
                                        omsi::kEditorVersion);
                            if (!us.notes.empty() && us.state != State::Failed) {
                                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.f);
                                ImGui::TextDisabled("%s", us.notes.c_str());
                                ImGui::PopTextWrapPos();
                            }
                            ImGui::Separator();
                            if (us.state == State::Downloading) {
                                ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("Descargando..."));
                                ImGui::ProgressBar(us.progress, ImVec2(360.f, 0.f));
                            } else if (us.state == State::Failed) {
                                ImGui::Text(omsi::ui::i18n::tr_lit("No se pudo actualizar: %s"), us.error.c_str());
                                if (ImGui::Button(omsi::ui::i18n::tr_lit("Cerrar"))) omsi::updater::dismiss();
                            } else {
                                const bool here = us.state == State::ReadyToRestart;
                                ImGui::TextUnformatted(here ? omsi::ui::i18n::tr_lit("Ya está descargada. Guardá tus cambios antes de reiniciar.")
                                                            : omsi::ui::i18n::tr_lit("Guardá tus cambios antes: al terminar la descarga, Feditor se reinicia."));
                                if (ImGui::Button(omsi::ui::i18n::tr_lit("Actualizar y reiniciar"))) {
                                    s_upd_now = true;
                                    if (!here) omsi::updater::start_download_and_install();
                                }
                                ImGui::SameLine();
                                if (ImGui::Button(omsi::ui::i18n::tr_lit("Al volver a abrirlo"))) omsi::updater::dismiss();
                                bool alone = omsi::updater::downloads_alone();
                                if (ImGui::Checkbox(omsi::ui::i18n::tr_lit("Descargar solas las versiones nuevas"), &alone)) omsi::updater::set_downloads_alone(alone);
                            }
                        }
                        ImGui::End();
                    }
                }
                bool notice_up = false; // the update window (the news say it themselves: ui/news_window.hpp)
                {
                    using omsi::updater::State;
                    const auto us = omsi::updater::status().state;
                    notice_up = !omsi::updater::dismissed() && (us == State::Available || us == State::Downloading || us == State::ReadyToRestart);
                }
                // the questions the editor asks by itself (ui/ask_dialogs.hpp), drawn with the panel
                {
                    static std::filesystem::path s_ask_root;
                    auto& af = ui::g_ask_frame;
                    if (view_only) {
                        af.map.clear();
                    } else if (af.map.empty() || s_ask_root != cfg.global.root) {
                        s_ask_root = cfg.global.root;
                        af.map = omsi::path_utf8(map::live_map_dir_from_folder(cfg.global.root).filename());
                    }
                    af.ready = boot_hidden_frames <= 0 && !stream_busy() && !panel.imgui_state().busy_overlay;
                    af.driving = bus_drive_active;
                    af.notice = notice_up;
                }
                // the drive pause: a banner while it lasts (in the cab and in the editor round the paused bus)
                if (sim_paused && omsi_bus && !play_shared.menu) {
                    ImDrawList* fg = ImGui::GetForegroundDrawList();
                    const ImGuiViewport* vp = ImGui::GetMainViewport();
                    const char* big = omsi::ui::i18n::tr_lit("PAUSA");
                    // ("small" is a macro of the Windows headers: sub_line)
                    const char* sub_line = bus_drive_active
                                               ? omsi::ui::i18n::tr_lit("P seguir  |  Shift+F7 editar con la simulación detenida  |  F7 bajarse")
                                               : omsi::ui::i18n::tr_lit("Simulación detenida  |  Shift+F7 volver al bus donde estabas");
                    const float scale = 2.2f;
                    ImFont* font = ImGui::GetFont();
                    const ImVec2 bs = ImVec2(ImGui::CalcTextSize(big).x * scale, ImGui::GetFontSize() * scale);
                    const ImVec2 ss = ImGui::CalcTextSize(sub_line);
                    const float cx = vp->Pos.x + vp->Size.x * 0.5f, top = vp->Pos.y + 70.f;
                    const float w = (std::max)(bs.x, ss.x) + 28.f;
                    fg->AddRectFilled(ImVec2(cx - w * 0.5f, top - 8.f), ImVec2(cx + w * 0.5f, top + bs.y + ss.y + 14.f),
                                      IM_COL32(0, 0, 0, 160), 8.f);
                    fg->AddText(font, ImGui::GetFontSize() * scale, ImVec2(cx - bs.x * 0.5f, top), IM_COL32(255, 210, 60, 255), big);
                    fg->AddText(ImVec2(cx - ss.x * 0.5f, top + bs.y + 4.f), IM_COL32(255, 255, 255, 230), sub_line);
                }
                bus_wheels_draw();
                cab_label_draw();
                ui::set_top_bar_asleep(bus_drive_active && omsi_bus && mouse_drive.on && !autopilot.on && !sim_paused);
                // driving with the mouse (O): OMSI's cross - the middle is straight ahead and no pedal, the cross where
                // the mouse holds the wheel (left / right) and the pedals (up / down)
                if (bus_drive_active && omsi_bus && omsi_bus->oo && mouse_drive.on && !autopilot.on && !sim_paused) {
                    ImDrawList* fg = ImGui::GetForegroundDrawList();
                    const ImGuiViewport* vp = ImGui::GetMainViewport();
                    const ImVec2 m(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f);
                    const ImVec2 p(vp->Pos.x + static_cast<float>(mouse_drive.px), vp->Pos.y + static_cast<float>(mouse_drive.py));
                    const auto line = [&](ImVec2 a, ImVec2 b, ImU32 col, float th) {
                        fg->AddLine(a, b, IM_COL32(0, 0, 0, 120), th + 2.f);
                        fg->AddLine(a, b, col, th);
                    };
                    // (one cross only: the middle is a dot, and the cursor's own arrow stays away over the picture)
                    fg->AddCircleFilled(m, 3.5f, IM_COL32(0, 0, 0, 120));
                    fg->AddCircleFilled(m, 2.f, IM_COL32(255, 255, 255, 150));
                    if (!mouse_drive.looking && !ImGui::GetIO().WantCaptureMouse) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
                    const ImU32 col = p.y < m.y - 4.f ? IM_COL32(110, 230, 120, 240) : p.y > m.y + 4.f ? IM_COL32(255, 105, 90, 240) : IM_COL32(255, 255, 255, 240);
                    line(ImVec2(p.x - 14.f, p.y), ImVec2(p.x + 14.f, p.y), col, 2.f);
                    line(ImVec2(p.x, p.y - 14.f), ImVec2(p.x, p.y + 14.f), col, 2.f);
                }
                duty_signs();
                car_works_draw();
                // a reminder now and then: how to stop driving, and how to get back to it
                if (const double t = glfwGetTime() - drive_hint.from; pad_prefs.hints && drive_hint.from >= 0.0 && t < 9.0 && drive_hint.drove && omsi_bus &&
                    !coop_walk_active && !play_shared.on && !ui::ui_auto_active()) {
                    const char* hint = drive_hint.was_driving
                                           ? omsi::ui::i18n::tr_lit("Escape: dejar de manejar   |   O: con el mouse   |   K: con volante o mando")
                                           : omsi::ui::i18n::tr_lit("Para volver a manejar: menú Buses, botón Manejar");
                    ImDrawList* fg = ImGui::GetForegroundDrawList();
                    const ImGuiViewport* vp = ImGui::GetMainViewport();
                    const float a = static_cast<float>(std::clamp((std::min)(t * 3.0, (9.0 - t) * 1.5), 0.0, 1.0));
                    const ImVec2 ts = ImGui::CalcTextSize(hint);
                    const ImVec2 tp(vp->Pos.x + (vp->Size.x - ts.x) * 0.5f, vp->Pos.y + vp->Size.y - 90.f);
                    fg->AddRectFilled(ImVec2(tp.x - 14.f, tp.y - 8.f), ImVec2(tp.x + ts.x + 14.f, tp.y + ts.y + 8.f), IM_COL32(0, 0, 0, static_cast<int>(170 * a)), 8.f);
                    fg->AddText(tp, IM_COL32(255, 255, 255, static_cast<int>(240 * a)), hint);
                }
                // walk mode: the controls as text at the bottom, and the crosshair of walk-edit
                if (coop_walk_active && !play_shared.on) {
                    ImDrawList* fg = ImGui::GetForegroundDrawList();
                    const ImGuiViewport* vp = ImGui::GetMainViewport();
                    const ImVec2 c(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f);
                    if (coop_walk_edit && !coop_walk_cursor) {
                        const ImU32 col = walk_hold_id != 0 ? IM_COL32(255, 210, 60, 230) : IM_COL32(255, 255, 255, 210);
                        fg->AddLine(ImVec2(c.x - 9.f, c.y), ImVec2(c.x - 3.f, c.y), col, 2.f);
                        fg->AddLine(ImVec2(c.x + 3.f, c.y), ImVec2(c.x + 9.f, c.y), col, 2.f);
                        fg->AddLine(ImVec2(c.x, c.y - 9.f), ImVec2(c.x, c.y - 3.f), col, 2.f);
                        fg->AddLine(ImVec2(c.x, c.y + 3.f), ImVec2(c.x, c.y + 9.f), col, 2.f);
                    }
                    const char* hint =
                        !coop_walk_edit
                            ? omsi::ui::i18n::tr_lit("PEATON  |  WASD caminar  Shift correr  Espacio saltar  mouse mirar  E cursor  F7 salir  Esc salir")
                        : coop_walk_cursor
                            ? omsi::ui::i18n::tr_lit("PEATON EDITOR (cursor)  |  usa la interfaz con el mouse  WASD caminar  E volver a mirar  F7 solo peaton")
                        : walk_hold_bus
                            ? omsi::ui::i18n::tr_lit("LLEVANDO EL BUS  |  apunta donde va  rueda girar  click / click derecho soltar")
                        : walk_hold_id != 0
                            ? omsi::ui::i18n::tr_lit("LLEVANDO OBJETO  |  apunta donde va  click / click derecho soltar  Supr borrar  R rotar  Ctrl+Z deshacer")
                            : omsi::ui::i18n::tr_lit("PEATON EDITOR  |  click seleccionar  G mover  X/Y/Z eje  F6 local/global  R rotar  Supr borrar  "
                              "Ctrl+Z/Y deshacer/rehacer  E cursor  F7 solo peaton / subir al bus");
                    const ImVec2 ts = ImGui::CalcTextSize(hint);
                    const ImVec2 tp(c.x - ts.x * 0.5f, vp->Pos.y + vp->Size.y - 120.f);
                    fg->AddRectFilled(ImVec2(tp.x - 10.f, tp.y - 5.f), ImVec2(tp.x + ts.x + 10.f, tp.y + ts.y + 5.f),
                                      IM_COL32(0, 0, 0, 150), 6.f);
                    fg->AddText(tp, IM_COL32(255, 255, 255, 235), hint);
                }
                // The selected object's .sco: meshes, LOD bands, vertices / triangles, materials, size and flags
                // (read once per .sco; the window comes back with every new selection after being closed).
                // Each LOD is a list item (vertices / triangles / meshes) with its materials under it; hovering a
                // material shows its texture (decoded on a worker the first time). Docked in the float layout.
                {
                    struct ScoMat {
                        std::string name;           // texture as the mesh names it
                        std::filesystem::path file; // resolved file ('' = not found)
                    };
                    struct ScoModel { // one [mesh] entry: its file, size and textures
                        std::string file;
                        bool is_x = false;
                        std::uint64_t verts = 0, tris = 0;
                        std::vector<ScoMat> mats;
                    };
                    struct ScoLod {
                        int meshes = 0;
                        float screensize = 0.f;
                        std::uint64_t verts = 0, tris = 0;
                        std::vector<ScoModel> models;
                    };
                    struct ScoStats {
                        int meshes = 0, o3d = 0, x = 0;
                        std::uint64_t verts = 0, tris = 0;
                        std::map<int, ScoLod> lods; // lod index -> band
                        std::vector<ScoMat> textures; // every material texture of the object, once
                        std::string flags, name;
                        float bw = 0.f, bl = 0.f, bh = 0.f;
                    };
                    static std::unordered_map<std::wstring, ScoStats> s_sco_stats;
                    static std::int32_t s_info_obj = -1;
                    static bool s_info_open = true;
                    const bool one_sel = selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size();
                    if (one_sel) {
                        const auto& o = edit_objects[static_cast<std::size_t>(selected_object)];
                        if (o.id != s_info_obj) {
                            s_info_obj = o.id;
                            s_info_open = true;
                        }
                        auto it = s_sco_stats.find(o.sco_path.native());
                        if (it == s_sco_stats.end()) {
                            ScoStats st;
                            st.name = omsi::path_text(o.sco_path.filename());
                            if (const sco::SceneryObject* so = cached_sco(o.sco_path)) {
                                std::set<std::string> all_tex;
                                auto add_mat = [&](ScoModel& md, const std::string& tex, const std::filesystem::path& file) {
                                    if (tex.empty()) return;
                                    bool dup = false;
                                    for (const auto& m : md.mats) dup |= m.name == tex;
                                    if (!dup) md.mats.push_back({tex, file});
                                    if (all_tex.insert(tex).second) st.textures.push_back({tex, file});
                                };
                                for (const auto& m : so->meshes) {
                                    ++st.meshes;
                                    auto& lb0 = st.lods[m.lod_index];
                                    ++lb0.meshes;
                                    lb0.screensize = m.lod_screensize;
                                    lb0.models.push_back({});
                                    auto& lb = lb0.models.back(); // (named lb: the counters below are per model)
                                    lb.file = omsi::path_text(m.mesh_file.filename());
                                    lb.is_x = !m.is_o3d;
                                    if (!m.is_o3d) {
                                        ++st.x;
                                        auto xf = xfile::load_x_file(m.mesh_file);
                                        if (!xf || xf->parts.empty()) {
                                            const auto alt = o.sco_path.parent_path() / "model" / m.mesh_file.filename();
                                            xf = xfile::load_x_file(alt);
                                        }
                                        if (xf) {
                                            for (const auto& part : xf->parts) {
                                                lb.verts += part.vertices.size();
                                                lb.tris += part.indices.size() / 3;
                                                add_mat(lb, part.texture_filename,
                                                        resolve_x_tex(m.mesh_file, o.sco_path, part.texture_filename));
                                            }
                                        }
                                        continue;
                                    }
                                    ++st.o3d;
                                    if (const auto mp = o3d::load_mapped_shared(m.mesh_file); mp && mp->valid()) {
                                        lb.verts += mp->mesh().vertex_count;
                                        lb.tris += mp->mesh().triangle_count;
                                        for (const auto& mat : mp->mesh().parse_materials()) {
                                            std::filesystem::path file;
                                            if (!mat.texture.empty())
                                                if (const auto r = gfx::dx12::resolve_texture_path_day(m.mesh_file, mat.texture,
                                                                                                       cfg.omsi_root))
                                                    file = *r;
                                            add_mat(lb, mat.texture, file);
                                        }
                                    }
                                }
                                // (the window listed every texture twice: under each model and again in
                                //  "Materiales"; that list now only holds [matl] textures no model names)
                                st.textures.clear();
                                for (const auto& t : so->material_textures)
                                    if (!t.empty() && all_tex.insert(t).second) {
                                        std::filesystem::path file;
                                        if (const auto r = gfx::dx12::resolve_texture_path_day(o.sco_path, t, cfg.omsi_root))
                                            file = *r;
                                        st.textures.push_back({t, file});
                                    }
                                for (auto& [li, lb] : st.lods) {
                                    for (const auto& md : lb.models) {
                                        lb.verts += md.verts;
                                        lb.tris += md.tris;
                                    }
                                    st.verts += lb.verts;
                                    st.tris += lb.tris;
                                }
                                if (so->has_boundingbox) {
                                    st.bw = so->bbox_w;
                                    st.bl = so->bbox_l;
                                    st.bh = so->bbox_h;
                                }
                                if (so->fixed) st.flags += "[fixed] ";
                                if (so->surface) st.flags += "[surface] ";
                                if (so->no_collision) st.flags += "[nocollision] ";
                                if (so->only_editor_mesh) st.flags += "[onlyeditor] ";
                                if (so->tree.valid) st.flags += "[tree] ";
                                if (so->special == sco::ScoSpecial::Carpark) st.flags += "[carpark_p] ";
                            }
                            if (s_sco_stats.size() > 512) s_sco_stats.clear();
                            it = s_sco_stats.emplace(o.sco_path.native(), std::move(st)).first;
                        }
                        if (s_info_open) {
                            const auto& st = it->second;
                            // a material row: its texture's preview while hovered
                            auto mat_row = [&](const ScoMat& m, const char* id_suffix) {
                                ImGui::PushID(id_suffix);
                                ImGui::PushID(m.name.c_str());
                                if (m.file.empty()) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.45f, 0.4f, 1.f));
                                ImGui::BulletText("%s", m.name.c_str());
                                if (m.file.empty()) ImGui::PopStyleColor();
                                if (ImGui::IsItemHovered()) {
                                    ImGui::BeginTooltip();
                                    if (m.file.empty()) {
                                        ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("Textura no encontrada"));
                                    } else {
                                        const auto pv = ui::texture_preview(m.file);
                                        if (pv.id != 0 && pv.w > 0 && pv.h > 0) {
                                            ImGui::Image(static_cast<ImTextureID>(pv.id),
                                                         ImVec2(static_cast<float>(pv.w), static_cast<float>(pv.h)));
                                        } else if (pv.failed) {
                                            ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("No se pudo leer la textura"));
                                        } else {
                                            ImGui::TextDisabled(omsi::ui::i18n::tr_lit("Cargando miniatura..."));
                                        }
                                        ImGui::TextDisabled("%s", omsi::path_text(m.file.filename()).c_str());
                                    }
                                    ImGui::EndTooltip();
                                }
                                ImGui::PopID();
                                ImGui::PopID();
                            };
                            // a section of the inspector (folds, scrolls with it, its height can be dragged)
                            const bool info_drawn =
                                ui::inspector_section_begin("Info .sco###sco_info_sec", &s_info_open, IM_COL32(90, 180, 220, 255));
                            if (info_drawn) {
                                ImGui::TextUnformatted(st.name.c_str());
                                ImGui::Text(omsi::ui::i18n::tr_lit("Id %d   Mallas: %d (%d .o3d, %d .x)"), o.id, st.meshes, st.o3d, st.x);
                                ImGui::Text(omsi::ui::i18n::tr_lit("Vertices: %llu   Triangulos: %llu"), static_cast<unsigned long long>(st.verts),
                                            static_cast<unsigned long long>(st.tris));
                                // the band the distance cull draws right now (setup_06 keeps it per object; one
                                // lookup, nothing recomputed)
                                int lod_now = st.lods.empty() ? 0 : st.lods.begin()->first;
                                if (const auto ds = s_dc_obj_slot.find(o.id); ds != s_dc_obj_slot.end() &&
                                                                              ds->second < s_dc_objs.size() &&
                                                                              s_dc_objs[ds->second].bands.size() > 1)
                                    lod_now = s_dc_objs[ds->second].pick;
                                // OMSI (TComplObj.GetLOD + Omsi.exe constants 2 / 180 / pi): screensize =
                                // 2 * radius / (distance * fov_deg * pi / 180), x Detailfactor; a [LOD] value is the
                                // share of the screen height the object must cover (0.1 = 10 %). The first band whose
                                // value <= screensize is drawn, so band i is seen out to 2r / (value * fov * detail).
                                float lod_radius = 0.f, lod_detail = 0.5f;
                                if (const auto ds = s_dc_obj_slot.find(o.id); ds != s_dc_obj_slot.end() && ds->second < s_dc_objs.size()) {
                                    const auto& rec = s_dc_objs[ds->second];
                                    if (rec.bounds.any)
                                        lod_radius = (std::max)(rec.bounds.radius, 0.5f * (std::max)(rec.bounds.max_x - rec.bounds.min_x,
                                                                                                     rec.bounds.max_y - rec.bounds.min_y));
                                    lod_detail = (std::max)(rec.detail_div, 1.e-3f);
                                }
                                constexpr float kLodFov = 0.25f * 3.14159265f; // the editor's camera (as the LOD cull)
                                auto lod_dist = [&](float thr) -> float {
                                    if (thr <= 1.e-6f || lod_radius <= 0.f) return -1.f; // drawn at any distance
                                    return 2.f * lod_radius / (thr * lod_detail * kLodFov);
                                };
                                ImGui::SeparatorText("LODs");
                                if (st.lods.size() > 1 && lod_radius > 0.f)
                                    ImGui::TextDisabled(omsi::ui::i18n::tr_lit("radio %.1f m  ·  detail %.2f  ·  FOV 45"), lod_radius, lod_detail);
                                float prev_far = 0.f;
                                for (const auto& [li, lb] : st.lods) {
                                    char range[96]{};
                                    if (st.lods.size() > 1) {
                                        const float far_m = lod_dist(lb.screensize);
                                        if (far_m < 0.f)
                                            std::snprintf(range, sizeof(range), "  [%g = %.0f%% pantalla · desde %.0f m]", lb.screensize,
                                                          lb.screensize * 100.f, prev_far);
                                        else
                                            std::snprintf(range, sizeof(range), "  [%g = %.1f%% pantalla · %.0f-%.0f m]", lb.screensize,
                                                          lb.screensize * 100.f, prev_far, far_m);
                                        if (far_m > 0.f) prev_far = far_m;
                                    }
                                    char hdr[300]{};
                                    std::snprintf(hdr, sizeof(hdr), (std::string("LOD %d%s  -  %llu v, %llu t, ") + omsi::ui::i18n::tr_lit("%d malla(s)") + "%s###lod%d").c_str(), li, range,
                                                  static_cast<unsigned long long>(lb.verts),
                                                  static_cast<unsigned long long>(lb.tris), lb.meshes,
                                                  li == lod_now && st.lods.size() > 1 ? "   << visible" : "", li);
                                    if (li == lod_now && st.lods.size() > 1)
                                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.95f, 0.5f, 1.f));
                                    const bool lod_open =
                                        ImGui::TreeNodeEx(hdr, li == st.lods.begin()->first ? ImGuiTreeNodeFlags_DefaultOpen : 0);
                                    if (li == lod_now && st.lods.size() > 1) ImGui::PopStyleColor();
                                    if (ImGui::IsItemHovered() && lb.screensize > 0.f)
                                        ImGui::SetTooltip("screensize %.3f", lb.screensize);
                                    if (lod_open) {
                                        // LOD -> model (.o3d / .x) -> its textures
                                        for (std::size_t mi = 0; mi < lb.models.size(); ++mi) {
                                            const auto& md = lb.models[mi];
                                            char mhdr[200]{};
                                            std::snprintf(mhdr, sizeof(mhdr), "%s  -  %llu v, %llu t###mdl%d_%zu", md.file.c_str(),
                                                          static_cast<unsigned long long>(md.verts),
                                                          static_cast<unsigned long long>(md.tris), li, mi);
                                            if (ImGui::TreeNodeEx(mhdr, lb.models.size() == 1 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
                                                if (md.mats.empty()) ImGui::TextDisabled(omsi::ui::i18n::tr_lit("(sin texturas)"));
                                                for (const auto& m : md.mats) mat_row(m, mhdr);
                                                ImGui::TreePop();
                                            }
                                        }
                                        ImGui::TreePop();
                                    }
                                }
                                char mh[64]{};
                                std::snprintf(mh, sizeof(mh), "Otras texturas [matl] (%zu)###sco_mats", st.textures.size());
                                if (!st.textures.empty() && ImGui::CollapsingHeader(mh)) {
                                    for (const auto& m : st.textures) mat_row(m, "all");
                                }
                                // a parking space: the OMSI vehicle that really spawned on it
                                if (const auto pk = parked_cars.find(o.id); pk != parked_cars.end() && !pk->second.car.empty()) {
                                    const auto& pc = pk->second;
                                    ImGui::SeparatorText(omsi::ui::i18n::tr_lit("Auto estacionado (spawneado)"));
                                    ImGui::TextUnformatted(omsi::path_text(pc.car.filename()).c_str());
                                    ImGui::TextDisabled(omsi::ui::i18n::tr_lit("%s  ·  lista parklist_p%s.txt%s"), omsi::path_text(pc.car.parent_path().filename()).c_str(),
                                                        pc.list_index == 0 ? "" : ("_" + std::to_string(pc.list_index)).c_str(),
                                                        pc.scheme >= 0 ? (omsi::ui::i18n::tr_lit("  ·  pintura ") + std::to_string(pc.scheme)).c_str() : "");
                                    if (const sco::SceneryObject* car = cached_sco(pc.car)) {
                                        std::map<int, int> lod_n;
                                        for (const auto& mr : car->meshes) ++lod_n[mr.lod_index];
                                        ImGui::TextDisabled(omsi::ui::i18n::tr_lit("%zu mallas, %zu LOD(s)"), car->meshes.size(), lod_n.size());
                                    }
                                    if (ImGui::Button(omsi::ui::i18n::tr_lit("Abrir carpeta del auto"))) {
                                        const std::wstring args = L"/select,\"" + pc.car.wstring() + L"\"";
                                        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
                                    }
                                } else if (parked_none.count(o.id)) {
                                    ImGui::SeparatorText(omsi::ui::i18n::tr_lit("Auto estacionado"));
                                    ImGui::TextDisabled(omsi::ui::i18n::tr_lit("Este lugar queda vacio (como en OMSI: 1 de cada 4)"));
                                }
                                if (ImGui::Button(omsi::ui::i18n::tr_lit("Abrir carpeta del .sco"))) {
                                    const std::wstring args = L"/select,\"" + o.sco_path.wstring() + L"\"";
                                    ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
                                }
                                if (st.bw > 0.f || st.bl > 0.f || st.bh > 0.f)
                                    ImGui::Text("Bounding box: %.2f x %.2f x %.2f m", st.bw, st.bl, st.bh);
                                if (!st.flags.empty()) ImGui::TextWrapped("%s", st.flags.c_str());
                                ImGui::Text("Pos: %.2f, %.2f, %.2f  Rot: %.1f", o.position.x, o.position.y, o.position.z,
                                            o.rotation_deg.x);
                            }
                            ui::inspector_section_end();
                        }
                    } else {
                        s_info_obj = -1;
                    }
                }
            }
            {
                auto _w_hud = main_watchdog.phase("imgui.end_frame_and_build");
                auto _perf_hud = frame_profiler.scope(MapEditorFrameProfiler::HudBuild);
                flush_ground_polys();
                imgui_overlay.end_frame_and_build();
            }
            {
                auto _w_cat = main_watchdog.phase("imgui.catalog_events");
                // Ultralight/ImGui clicks arrive after take_events(); drain at frame end.
                const auto catalog_ev = panel.drain_catalog_pending();
                open_catalog_browser_from_cev(catalog_ev);
                handle_catalog_panel_events(catalog_ev);
            }
            frame_profiler.end_segment(MapEditorFrameProfiler::ImGuiBuild);
        }

        {
            // Path editor panel requests. The ImGui tab mutates the shared PathEditorState directly;
            // actions that need an undo snapshot are requested here so we can push it *before* the
            // mutation. Then any pending rail rebuild is flushed.
            auto _w_sco = main_watchdog.phase("path_editor_actions");
            if (sco_path_edit.active) {
                if (sco_path_edit.before.valid) {
                    // a field of the tab was changed: the step is how it was
                    sco_path_edit.before.valid = false;
                    std::swap(sco_path_edit.paths, sco_path_edit.before.paths);
                    std::swap(sco_path_edit.tl, sco_path_edit.before.tl);
                    std::swap(sco_path_edit.has_tl, sco_path_edit.before.has_tl);
                    push_undo("sco_path_panel");
                    std::swap(sco_path_edit.paths, sco_path_edit.before.paths);
                    std::swap(sco_path_edit.tl, sco_path_edit.before.tl);
                    std::swap(sco_path_edit.has_tl, sco_path_edit.before.has_tl);
                }
                // a button in the middle of a move: the path is left where it is first
                if (sco_path_edit.req_new || sco_path_edit.req_duplicate || sco_path_edit.req_delete || sco_path_edit.req_paste ||
                    sco_path_edit.req_save || sco_path_edit.req_exit || sco_path_edit.req_undo || sco_path_edit.req_redo)
                    sco_path_finish_drag();
                if (sco_path_edit.req_props.valid) {
                    const auto want = std::exchange(sco_path_edit.req_props, {});
                    const auto file = sco_path_edit.sco_path;
                    sco_path_finish_drag();
                    bool ok = false;
                    if (auto header = sco::read_sco_header(file)) {
                        sco_headers[file] = std::move(*header);
                        push_undo("sco_props");
                        ok = sco::rewrite_sco_header(file, want.name, want.complexity, want.render, want.abs_height, want.only_editor, want.no_collision, want.fixed, want.lightmap);
                        header = sco::read_sco_header(file);
                        if (!ok || !header || *header == sco_headers[file]) pop_undo("sco_props"); // nothing to take back
                        else sco_headers[file] = std::move(*header);
                        ++sco_path_edit.props_read;
                    }
                    panel.set_status(ok ? omsi::ui::i18n::tr_lit("Props .sco guardadas") : omsi::ui::i18n::tr_lit("No se pudo guardar props .sco"));
                }
                if (sco_path_edit.req_new) sco_start_new_path();
                if (sco_path_edit.req_aa_toggle && edit_mode != EditMode::None) sco_path_edit.req_aa_toggle = false;
                if (sco_path_edit.req_duplicate) sco_clone_sel_path();
                if (sco_path_edit.req_delete) {
                    std::vector<int> del = sco_path_edit.selected;
                    if (del.empty() && sco_path_edit.has_index(sco_path_edit.sel))
                        del.push_back(sco_path_edit.sel);
                    if (!del.empty()) {
                        push_undo("sco_path_del");
                        std::sort(del.begin(), del.end(), std::greater<int>());
                        for (int i : del)
                            if (sco_path_edit.has_index(i))
                                sco_path_edit.paths.erase(sco_path_edit.paths.begin() + i);
                        sco_path_edit.selected.clear();
                        sco_path_edit.sel = -1;
                        sco_path_edit.dirty = true;
                        sco_path_edit.rebuild_requested = true;
                    }
                }
                if (sco_path_edit.req_copy) {
                    sco_path_edit.clip.clear();
                    if (!sco_path_edit.selected.empty()) {
                        for (int i : sco_path_edit.selected)
                            if (sco_path_edit.has_index(i)) sco_path_edit.clip.push_back(sco_path_edit.paths[i]);
                    } else {
                        sco_path_edit.clip = sco_path_edit.paths;
                    }
                    panel.set_status(omsi::ui::i18n::tr_lit("Copiados ") + std::to_string(sco_path_edit.clip.size()) + " paths");
                }
                if (sco_path_edit.req_paste && !sco_path_edit.clip.empty()) {
                    push_undo("sco_path_paste");
                    for (auto p : sco_path_edit.clip) sco_path_edit.paths.push_back(std::move(p));
                    sco_path_edit.select_only(static_cast<int>(sco_path_edit.paths.size()) - 1);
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
                    sco_path_edit.rebuild_requested = true;
                    sco_path_arm_live();
                }
                if (sco_path_edit.req_save) sco_path_save();
                if (sco_path_edit.req_exit) try_exit_sco_path_edit();
                if (sco_path_edit.req_undo) history_step_wanted = -1; // (the next frame, as Ctrl+Z)
                if (sco_path_edit.req_redo) history_step_wanted = 1;
                sco_path_edit.req_new = sco_path_edit.req_duplicate = sco_path_edit.req_delete = false;
                sco_path_edit.req_copy = sco_path_edit.req_paste = false;
                sco_path_edit.req_save = sco_path_edit.req_exit = sco_path_edit.req_snap_to_spline = false;
                sco_path_edit.req_undo = sco_path_edit.req_redo = false;
                if (sco_path_edit.rebuild_requested) {
                    sco_path_edit.rebuild_requested = false;
                    rebuild_path_rails_for_owner(sco_path_edit.object_id, true);
                }
            }
        }

        {
            auto _watch_render = main_watchdog.phase("render_cpu_dx12");
            auto _perf = frame_profiler.scope(MapEditorFrameProfiler::Render);
            if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: pre_render");
            try {
                // The clock runs (Vista > El tiempo corre), x time_speed; past midnight the date moves on.
                {
                    auto& stw = panel.imgui_state();
                    static double s_clock_last = glfwGetTime();
                    const double clock_now = glfwGetTime();
                    double clock_dt = clock_now - s_clock_last;
                    s_clock_last = clock_now;
                    if (!(clock_dt > 0.0) || clock_dt > 0.5) clock_dt = 0.0;
                    if (stw.time_running && clock_dt > 0.0 && !sim_paused) { // (the drive pause stops the clock too)
                        stw.sim_hour += static_cast<float>(clock_dt * static_cast<double>(stw.time_speed) / 3600.0);
                        while (stw.sim_hour >= 24.f) {
                            stw.sim_hour -= 24.f;
                            static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
                            const bool leap = (stw.sim_year % 4 == 0 && stw.sim_year % 100 != 0) || stw.sim_year % 400 == 0;
                            const int dim = kDays[(std::clamp)(stw.sim_month, 1, 12) - 1] + (stw.sim_month == 2 && leap ? 1 : 0);
                            if (++stw.sim_day > dim) {
                                stw.sim_day = 1;
                                if (++stw.sim_month > 12) {
                                    stw.sim_month = 1;
                                    ++stw.sim_year;
                                }
                            }
                        }
                    }
                    // chrono scenarios for the Vista stepper (by start date), once
                    static bool s_chrono_ui = false;
                    if (!s_chrono_ui) {
                        s_chrono_ui = true;
                        std::vector<std::pair<int, std::string>> ev;
                        for (const auto& sc : chrono_scenarios)
                            if (sc.start_date != 0 || sc.end_date != 0)
                                ev.push_back({sc.start_date != 0 ? sc.start_date : sc.end_date, sc.name});
                        std::stable_sort(ev.begin(), ev.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                        stw.chrono_event_dates.clear();
                        stw.chrono_event_names.clear();
                        for (auto& e : ev) {
                            stw.chrono_event_dates.push_back(e.first);
                            stw.chrono_event_names.push_back(std::move(e.second));
                        }
                        stw.chrono_date = editor_ui_settings.chrono_date;
                    }
                    if (stw.chrono_pick >= 0) {
                        const int pick = stw.chrono_pick;
                        stw.chrono_pick = -1;
                        const int new_date = (pick == 0 || pick > static_cast<int>(stw.chrono_event_dates.size()))
                                                 ? 0
                                                 : stw.chrono_event_dates[static_cast<std::size_t>(pick - 1)];
                        if (new_date != editor_ui_settings.chrono_date) {
                            if (!dirty_tile_keys.empty()) {
                                panel.set_status(omsi::ui::i18n::tr_lit("Cronos: guardá o descartá los cambios del mapa antes de cambiar de crono"));
                            } else {
                                if (new_date != 0) {
                                    stw.sim_year = new_date / 10000;
                                    stw.sim_month = (std::clamp)((new_date / 100) % 100, 1, 12);
                                    stw.sim_day = (std::clamp)(new_date % 100, 1, 31);
                                }
                                stw.chrono_date = new_date;
                                persist_ui_settings();
                                editor_ui_settings.chrono_date = new_date;
                                editor_ui_settings.chrono_map = omsi::path_utf8(cfg.global.root);
                                save_ui_settings_soon();
                                // reload the same map (same entry point) with the scenarios of the new date
                                std::filesystem::path reload_cfg = cfg.global.global_cfg_path;
                                if (cfg.workspace && !cfg.workspace->actual_dir.empty()) {
                                    // (as Archivo > Cargar mapa: the map's own folder, not the *_actual copy)
                                    const auto live = map::workspace_live_map_dir(*cfg.workspace);
                                    if (!live.empty()) reload_cfg = live / "global.cfg";
                                }
                                if (cfg.switch_map_out) *cfg.switch_map_out = reload_cfg;
                                if (cfg.switch_omsi_out) *cfg.switch_omsi_out = cfg.omsi_root;
                                if (cfg.switch_entry_out) *cfg.switch_entry_out = cfg.entry_index;
                                if (cfg.switch_view_only_out) *cfg.switch_view_only_out = cfg.view_only;
                                log::info("chrono: preview date " + std::to_string(new_date) + " -> reload map");
                                glfwSetWindowShouldClose(window, GLFW_TRUE);
                            }
                        }
                    }
                }
                // Vista sim time → sky / season / sun (no openOMSI lighting port).
                {
                    const auto& st = panel.imgui_state();
                    const int doy = omsi::sky::day_of_year(st.sim_month, st.sim_day);
                    // Where the map lies on the Earth: a [worldcoordinates] map's tiles are Web-Mercator z16
                    // tiles (map_geo_tools), so its first tile gives latitude / longitude; any other map keeps
                    // evaluate's default, Berlin (OMSI's home - its stock maps carry no position).
                    static std::filesystem::path s_geo_map;
                    static float s_lat = 0.f, s_lon = 0.f;
                    if (s_geo_map != cfg.global.global_cfg_path) {
                        s_geo_map = cfg.global.global_cfg_path;
                        s_lat = s_lon = 0.f;
                        if (cfg.global.world_coordinates && !cfg.global.tiles.empty()) {
                            const auto& t0 = cfg.global.tiles.front();
                            // (map_geo_tools latlon_from_world_grid: z16 tile x = grid_x + 32768, y = 32767 - grid_y)
                            const double n16 = 65536.0;
                            const double tx = static_cast<double>(t0.grid_x) + 32768.0 + 0.5;
                            const double ty = 32767.0 - static_cast<double>(t0.grid_y) + 0.5;
                            s_lon = static_cast<float>(tx / n16 * 360.0 - 180.0);
                            s_lat = static_cast<float>(std::atan(std::sinh(3.14159265358979 * (1.0 - 2.0 * ty / n16))) * 180.0 /
                                                       3.14159265358979);
                            if (!(std::fabs(s_lat) <= 85.f) || !(std::fabs(s_lon) <= 180.f)) s_lat = s_lon = 0.f;
                        }
                        log::info("sky: sun / moon for lat " + std::to_string(s_lat == 0.f && s_lon == 0.f ? 52.505f : s_lat) +
                                  " lon " + std::to_string(s_lat == 0.f && s_lon == 0.f ? 13.2782f : s_lon));
                    }
                    // (the hour set is the map's own: with Berlin's zone the sun rose over Buenos Aires at noon)
                    float zone_h = st.timezone_h;
                    if ((s_lat != 0.f || s_lon != 0.f) && std::fabs(zone_h - s_lon / 15.f) > 3.5f)
                        zone_h = s_lat < -21.8f && s_lon > -73.6f && s_lon < -53.f ? -3.f : std::round(s_lon / 15.f); // (-3: Argentina, Uruguay)
                    const auto sky = omsi::sky::evaluate(doy, st.sim_hour, s_lat, s_lon, zone_h, st.weather_id);
                    omsi::gfx::set_texture_season(sky.season_dir, sky.prefer_night, sky.night_blend);
                    static std::uint64_t s_season_gen = 0;
                    const std::uint64_t gen = [&]() {
                        std::lock_guard<std::mutex> lk(omsi::gfx::texture_season_mu());
                        return omsi::gfx::texture_season_state().generation;
                    }();
                    if (gen != s_season_gen) {
                        s_season_gen = gen;
                        // Spread season/night rebinds across frames — never sync-reload all slots.
                        renderer.begin_season_texture_rebind();
                    }
                    (void)renderer.pump_season_texture_rebinds(3);
                    (void)renderer.pump_late_textures(16); // (3 ms cap inside)
                    renderer.pump_far_textures();
                    // Night map fade (OMSI night blend) + vegetation wind. Wind direction/strength live in the
                    // shared omsi::wind state; the weather id picks the default strength (m/s).
                    {
                        static int s_wind_wid = -1;
                        static const float kWindMs[4] = {1.5f, 3.5f, 6.0f, 4.5f}; // clear, cloudy, rain, snow
                        const int wid = (st.weather_id >= 0 && st.weather_id < 4) ? st.weather_id : 0;
                        if (wid != s_wind_wid) {
                            s_wind_wid = wid;
                            omsi::wind::set(0.8f, 0.6f, kWindMs[wid]);
                        }
                        const auto w = omsi::wind::snapshot();
                        renderer.set_scene_night_wind(sky.night_blend, w.dir_x * w.strength_ms, w.dir_y * w.strength_ms);
                        // (the AI traffic switches its cars' lights on with the street lights: openOMSI's `night`,
                        //  its AI_Light - at dusk already, as openOMSI does below 3/4 of the daylight)
                        ai_traffic_night = sky.night_blend > 0.25f; // (handed over before its next tick)
                    }
                    static float s_rain_k = 0.f; // how far the rain has taken the light over (eased below)
                    {
                        // Scenery lights at night: the [maplight]s of the placed objects (openOMSI lights the
                        // street with them; [light_enh] are coronas), the 64 nearest to the camera.
                        using SceneLightT = std::remove_reference_t<decltype(renderer)>::SceneLight;
                        static std::vector<SceneLightT> s_obj_lights;
                        static double s_obj_lights_t = -1.0;
                        const double now_l = glfwGetTime();
                        if (sky.night_blend < 0.03f) {
                            s_obj_lights.clear();
                        // (glfw time starts again at 0 when another map is loaded in this process: the last
                        //  refresh time of the old map lay in the future and the lights never refreshed)
                        } else if (now_l - s_obj_lights_t > 0.3 || now_l < s_obj_lights_t) {
                            s_obj_lights_t = now_l;
                            s_obj_lights.clear();
                            float cex = 0.f, cey = 0.f, cez = 0.f;
                            camera.eye_position(cex, cey, cez);
                            // every light of the view radius (300 / 2000 m...), the nearest 512 (the renderer
                            // bins them in a world grid: a pixel only loops the lights that reach it)
                            const float kLightReach =
                                editor_visual_radius_m > 0.f ? (std::max)(editor_visual_radius_m, 150.f) : 2000.f;
                            // per object, its lights in world space are kept until it moves (building them -
                            // the .sco lookup, the world matrix, every [maplight] - for each object in a
                            // 2 km radius three times a second was a spike of its own)
                            struct XLightC {
                                float x, y, z, range, r, g, b;
                                int le; // >= 0: [light_enh] index whose variable switches it
                            };
                            struct XObjL {
                                bool valid = false;
                                float tx = 0.f, ty = 0.f, tz = 0.f;
                                std::vector<XLightC> v;
                            };
                            static std::unordered_map<std::int32_t, XObjL> s_xl_cache;
                            if (s_xl_cache.size() > 200000) s_xl_cache.clear();
                            ensure_edit_obj_index();
                            std::unordered_set<std::int32_t> done;
                            struct Cand {
                                float d2;
                                SceneLightT l;
                            };
                            std::vector<Cand> cands;
                            for (const auto& sp : scene_places) {
                                if (!sp.alive || sp.is_tree) continue;
                                const float dx = sp.tx - cex, dy = sp.ty - cey;
                                if (dx * dx + dy * dy > kLightReach * kLightReach) continue;
                                if (!done.insert(sp.object_id).second) continue;
                                XObjL& ce = s_xl_cache[sp.object_id];
                                if (!ce.valid || ce.tx != sp.tx || ce.ty != sp.ty || ce.tz != sp.tz) {
                                    ce.valid = true;
                                    ce.tx = sp.tx;
                                    ce.ty = sp.ty;
                                    ce.tz = sp.tz;
                                    ce.v.clear();
                                    const auto it = edit_obj_by_id.find(sp.object_id);
                                    if (it == edit_obj_by_id.end() || !it->second) {
                                        ce.valid = false; // (not indexed yet: try again next time)
                                        continue;
                                    }
                                    const auto& o = *it->second;
                                    const sco::SceneryObject* sc = cached_sco(o.sco_path);
                                    if (!sc) {
                                        ce.valid = false;
                                        continue;
                                    }
                                    if (sc->maplights.empty() && sc->lights.empty()) continue;
                                    const XMMATRIX wm = sco_world_matrix(o, nullptr, sp.tz - o.position.z, 0.f, 0.f);
                                    for (std::size_t k = 0; k < sc->maplights.size(); ++k) {
                                        const auto& ml = sc->maplights[k];
                                        bool dup = false;
                                        for (std::size_t q = 0; q < k && !dup; ++q) {
                                            const auto& o2 = sc->maplights[q];
                                            dup = o2.position.x == ml.position.x && o2.position.y == ml.position.y &&
                                                  o2.position.z == ml.position.z && o2.radius == ml.radius;
                                        }
                                        if (dup) continue;
                                        DirectX::XMFLOAT3 w{};
                                        DirectX::XMStoreFloat3(&w, xform_point(wm, ml.position.x, ml.position.y, ml.position.z));
                                        // (openOMSI Enhanced picture: a [maplight] of up to 25 m - street lamps 8-20,
                                        //  a canopy 10-20, a floodlight mast 20 - fills its declared core at full
                                        //  colour; only a building's window glow, 60 / 120 m, is held to 15 m at a
                                        //  fifth. x2: the night picture is lit by these pools)
                                        const bool window_glow = ml.radius > 25.f;
                                        const float glow = (window_glow ? 0.2f * 0.75f : 0.75f) * 2.f;
                                        ce.v.push_back({w.x, w.y, w.z, window_glow ? 15.f : (std::max)(ml.radius, 0.5f),
                                                        ml.color.x * glow, ml.color.y * glow, ml.color.z * glow, -1});
                                    }
                                    // [light_enh] coronas of an object without [maplight]s (traffic lights, signs):
                                    // a small glow in their colour, on while their variable is
                                    if (sc->maplights.empty()) {
                                        for (std::size_t k = 0; k < sc->lights.size(); ++k) {
                                            const auto& le = sc->lights[k];
                                            DirectX::XMFLOAT3 w{};
                                            DirectX::XMStoreFloat3(&w, xform_point(wm, le.position.x, le.position.y,
                                                                                   le.position.z));
                                            ce.v.push_back({w.x, w.y, w.z, (std::clamp)(le.size * 3.f, 0.4f, 4.f),
                                                            le.color.x * 1.5f, le.color.y * 1.5f, le.color.z * 1.5f,
                                                            le.variable.empty() ? -2 : static_cast<int>(k)});
                                        }
                                    }
                                }
                                if (ce.v.empty()) continue;
                                const sco::SceneryObject* sc_vars = nullptr;
                                for (const auto& c : ce.v) {
                                    float on = 1.f;
                                    if (c.le >= 0) {
                                        if (!sc_vars) {
                                            const auto it = edit_obj_by_id.find(sp.object_id);
                                            if (it != edit_obj_by_id.end() && it->second)
                                                sc_vars = cached_sco(it->second->sco_path);
                                            if (!sc_vars) break;
                                        }
                                        if (static_cast<std::size_t>(c.le) >= sc_vars->lights.size()) continue;
                                        on = scenery_scripts.float_var(sp.object_id, sc_vars->lights[static_cast<std::size_t>(c.le)].variable);
                                        if (!(on > 0.05f)) continue;
                                        on = (std::min)(on, 1.f);
                                    }
                                    SceneLightT l{};
                                    l.x = c.x;
                                    l.y = c.y;
                                    l.z = c.z;
                                    l.range = c.range;
                                    l.r = c.r * on;
                                    l.g = c.g * on;
                                    l.b = c.b * on;
                                    l.intensity = sky.night_blend;
                                    const float ex = c.x - cex, ey = c.y - cey, ez = c.z - cez;
                                    cands.push_back({ex * ex + ey * ey + ez * ez, l});
                                }
                            }
                            constexpr std::size_t kMaxLights = 512;
                            if (cands.size() > kMaxLights) {
                                std::nth_element(cands.begin(), cands.begin() + kMaxLights, cands.end(),
                                                 [](const Cand& a, const Cand& b) { return a.d2 < b.d2; });
                                cands.resize(kMaxLights);
                            }
                            std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.d2 < b.d2; });
                            for (const auto& c : cands) s_obj_lights.push_back(c.l);
                        } else {
                            for (auto& l : s_obj_lights) l.intensity = sky.night_blend;
                        }
                        // the vehicles' lit lamps (AI traffic, the bus): openOMSI evaluates them from each car's
                        // script (headlights, brake, blinkers). A glow on the lamp and the body round it, and for
                        // a headlight the pool it throws on the road ahead. Every frame: they move.
                        static std::vector<SceneLightT> s_all_lights;
                        static std::vector<float> s_lamp_buf;
                        s_all_lights.clear();
                        // the bus's saloon lamps ([interiorlight], by day as well): they light only its meshes that
                        // name them in [illumination_interior] - interior-only lights, never the street or the body
                        if (omsi_bus && omsi_bus->oo) {
                            static std::vector<float> s_in_buf(32 * 8);
                            const std::size_t nin = oo_bus_interior_lights(omsi_bus->oo, s_in_buf.data(), 32);
                            for (std::size_t i = 0; i < nin; ++i) {
                                const float* q = &s_in_buf[i * 8];
                                SceneLightT l{};
                                l.x = q[0];
                                l.y = q[1];
                                l.z = q[2];
                                // (OMSI's D3D point light 1 / (d² / range²): full within the range, the range the core)
                                l.range = q[3];
                                l.r = q[4];
                                l.g = q[5];
                                l.b = q[6];
                                l.intensity = q[7]; // as bright by day as at night (a lit lamp is lit)
                                l.interior = 1.f;
                                s_all_lights.push_back(l);
                            }
                        }
                        // coronas ([light_enh] / [light_enh_2] glows, by day as well, dimmer): the bus's and the AI
                        // cars' lit lamps, drawn as glows at the lamps (OMSI's light textures - they light nothing)
                        // (the AI cars' lit lamps: read by the traffic's frame, see ai_lamps)
                        const std::vector<float>& s_ai_lamps = ai_lamps;
                        const std::size_t n_ai_lamps = ai_lamps_n;
                        {
                            // The lit lamps of the scenery glow too: traffic lights and signs by day as well, in
                            // their lamp's colour, street lamps by night. The places are gone through a slice a
                            // picture, what is lit is looked at ten times a second.
                            struct GlowL {
                                float x, y, z, dx, dy, dz, size, r, g, b; // (size: + 200 street, + 300 signal)
                                std::string var;                          // its switch, empty: by night
                            };
                            struct GlowObj {
                                float tx = 0.f, ty = 0.f, tz = 0.f;
                                std::uint32_t round = 0;
                                std::vector<GlowL> v;
                            };
                            static std::unordered_map<std::int32_t, GlowObj> s_glow; // only objects that have lamps
                            static std::vector<std::pair<std::int32_t, std::uint8_t>> s_glow_place; // per place: 1 none
                            static std::vector<float> s_glow_lit; // 10 floats each, nearest first
                            static std::size_t s_glow_i = 0;
                            static std::uint32_t s_glow_round = 1;
                            static std::uint64_t s_glow_sco = 0;
                            static double s_glow_t = -1.0;
                            const double now_g = glfwGetTime();
                            if (now_g < s_glow_t || s_glow_sco != sco::sco_cache_version()) { // (another map, a .sco read again)
                                s_glow.clear();
                                s_glow_place.clear();
                                s_glow_lit.clear();
                                s_glow_i = 0;
                                s_glow_t = -1.0;
                                s_glow_sco = sco::sco_cache_version();
                            }
                            // A signal head without a [light_enh] (arrows, pedestrians) could not be read from far off:
                            // its lamps are its red / yellow / green [visible] lenses. Once per .sco.
                            static std::unordered_map<const sco::SceneryObject*, std::vector<sco::ScoLightEnh>> s_lens;
                            static std::uint64_t s_lens_sco = 0;
                            if (s_lens_sco != s_glow_sco) {
                                s_lens.clear();
                                s_lens_sco = s_glow_sco;
                            }
                            const auto lens_lamps = [&](const map::MapObjectInst& o, const sco::SceneryObject& sc)
                                -> const std::vector<sco::ScoLightEnh>& {
                                if (!sc.lights.empty() || !sc.maplights.empty() || sc.visible_links.empty() || sc.script_files.empty())
                                    return sc.lights;
                                auto [it, fresh] = s_lens.try_emplace(&sc);
                                if (!fresh) return it->second;
                                for (const auto& link : sc.visible_links) {
                                    std::string n = link.var_name;
                                    for (char& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                                    const int c = n == "red" ? 0 : n == "yellow" ? 1 : n == "green" ? 2 : -1;
                                    if (c < 0 || link.value != 1.f || link.mesh_index < 0 ||
                                        static_cast<std::size_t>(link.mesh_index) >= sc.meshes.size())
                                        continue;
                                    const auto& mr = sc.meshes[static_cast<std::size_t>(link.mesh_index)];
                                    if (!mr.is_o3d) continue;
                                    const auto mapped = o3d::load_mapped_shared(
                                        sco::resolve_sco_o3d(o.sco_path.parent_path(), omsi::path_text(mr.mesh_file)));
                                    if (!mapped || !mapped->valid()) continue;
                                    std::vector<o3d::Vertex> verts;
                                    o3d::prepare_o3d_mesh_vertices_for_gpu(mapped->mesh(), verts);
                                    if (verts.empty()) continue;
                                    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}, nn[3] = {0.f, 0.f, 0.f};
                                    for (const auto& v : verts)
                                        for (int k = 0; k < 3; ++k) {
                                            lo[k] = (std::min)(lo[k], v.position[k]);
                                            hi[k] = (std::max)(hi[k], v.position[k]);
                                            nn[k] += v.normal[k] / static_cast<float>(verts.size());
                                        }
                                    // (a lens, not a whole lit sign)
                                    if (hi[0] - lo[0] > 0.6f || hi[1] - lo[1] > 0.6f || hi[2] - lo[2] > 0.6f) continue;
                                    sco::ScoLightEnh le{};
                                    le.position.x = 0.5f * (lo[0] + hi[0]);
                                    le.position.y = 0.5f * (lo[1] + hi[1]);
                                    le.position.z = 0.5f * (lo[2] + hi[2]);
                                    le.omni = std::hypot(nn[0], nn[1], nn[2]) < 0.5f;
                                    le.direction.x = nn[0];
                                    le.direction.y = nn[1];
                                    le.direction.z = nn[2];
                                    le.color.x = c == 0 ? 1.f : c == 1 ? 0.94f : 0.f;
                                    le.color.y = c == 0 ? 0.f : c == 1 ? 0.55f : 0.78f;
                                    le.color.z = c == 2 ? 0.59f : 0.f;
                                    le.size = 0.2f;
                                    le.variable = link.var_name;
                                    it->second.push_back(std::move(le));
                                }
                                return it->second;
                            };
                            ensure_edit_obj_index();
                            s_glow_place.resize(scene_places.size());
                            int looked_up = 0;
                            for (int step = 0; step < 1500 && looked_up < 60 && !scene_places.empty(); ++step) {
                                if (s_glow_i >= scene_places.size()) {
                                    s_glow_i = 0;
                                    ++s_glow_round;
                                    for (auto it = s_glow.begin(); it != s_glow.end();) // (gone from the map)
                                        it = s_glow_round - it->second.round > 1u ? s_glow.erase(it) : std::next(it);
                                    break;
                                }
                                const std::size_t pi = s_glow_i++;
                                const auto& sp = scene_places[pi];
                                if (!sp.alive || sp.is_tree) continue;
                                auto& known = s_glow_place[pi];
                                if (known.first == sp.object_id && known.second == 1) continue;
                                if (auto had = s_glow.find(sp.object_id); had != s_glow.end()) {
                                    auto& g = had->second;
                                    if (g.tx == sp.tx && g.ty == sp.ty && g.tz == sp.tz) {
                                        g.round = s_glow_round;
                                        continue;
                                    }
                                    if (g.round == s_glow_round) continue; // (another mesh of the same object)
                                }
                                const auto oit = edit_obj_by_id.find(sp.object_id);
                                if (oit == edit_obj_by_id.end() || !oit->second) continue;
                                ++looked_up;
                                const auto& o = *oit->second;
                                const sco::SceneryObject* sc = cached_sco(o.sco_path);
                                if (!sc) continue;
                                GlowObj g;
                                g.tx = sp.tx;
                                g.ty = sp.ty;
                                g.tz = sp.tz;
                                g.round = s_glow_round;
                                const auto& lamps = lens_lamps(o, *sc);
                                if (!lamps.empty() || !sc->maplights.empty()) {
                                    const XMMATRIX wm = sco_world_matrix(o, nullptr, sp.tz - o.position.z, 0.f, 0.f);
                                    for (const auto& le : lamps) {
                                        if (g.v.size() >= 24) break;
                                        const bool lamp = !sc->maplights.empty() || le.variable.empty() || is_nightlight_var(le.variable);
                                        DirectX::XMFLOAT3 w{}, a{};
                                        DirectX::XMStoreFloat3(&w, xform_point(wm, le.position.x, le.position.y, le.position.z));
                                        if (!le.omni)
                                            DirectX::XMStoreFloat3(&a, DirectX::XMVector3TransformNormal(
                                                                           DirectX::XMVectorSet(le.direction.x, le.direction.y, le.direction.z, 0.f), wm));
                                        g.v.push_back({w.x, w.y, w.z, a.x, a.y, a.z,
                                                       lamp ? 200.f + (std::clamp)(le.size * 0.5f, 0.12f, 0.6f)
                                                            : 300.f + (std::clamp)(le.size * 0.5f, 0.10f, 0.35f),
                                                       le.color.x, le.color.y, le.color.z,
                                                       lamp ? std::string{} : le.variable}); // (a lamp goes with the night: NightlightA is OMSI's own, no script has it)
                                    }
                                    if (sc->lights.empty()) {
                                        // a [maplight] says where the light comes from, not that a lamp hangs there: only
                                        // of what is called a lamp (a house's would be balls of light before its wall)
                                        std::string name = omsi::path_text(o.sco_path);
                                        for (char& ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                                        bool is_lamp = false;
                                        for (const char* word : {"lamp", "latern", "leucht", "licht", "light", "strlt", "farol", "lumin", "candeeir", "poste"})
                                            is_lamp = is_lamp || name.find(word) != std::string::npos;
                                        for (const auto& ml : sc->maplights) {
                                            if (!is_lamp || g.v.size() >= 8) break;
                                            if (ml.radius > 25.f || ml.position.z < 2.f) continue;
                                            bool dup = false;
                                            DirectX::XMFLOAT3 w{};
                                            DirectX::XMStoreFloat3(&w, xform_point(wm, ml.position.x, ml.position.y, ml.position.z));
                                            for (const auto& q : g.v) dup = dup || std::hypot(q.x - w.x, q.y - w.y, q.z - w.z) < 0.3f;
                                            if (dup) continue;
                                            g.v.push_back({w.x, w.y, w.z, 0.f, 0.f, 0.f, 200.3f, ml.color.x, ml.color.y, ml.color.z, {}});
                                        }
                                    }
                                }
                                known = {sp.object_id, static_cast<std::uint8_t>(g.v.empty() ? 1 : 2)};
                                if (g.v.empty()) s_glow.erase(sp.object_id);
                                else s_glow[sp.object_id] = std::move(g);
                            }
                            constexpr std::size_t kCoronaCap = 256;  // (kSwCoronaMax)
                            constexpr std::size_t kGlowScenery = 80; // always room for these
                            if (now_g - s_glow_t > 0.1) {
                                s_glow_t = now_g;
                                s_glow_lit.clear();
                                float gx = 0.f, gy = 0.f, gz = 0.f;
                                camera.eye_position(gx, gy, gz);
                                struct Lit {
                                    float d2;
                                    std::array<float, 10> q;
                                };
                                static std::vector<Lit> s_lit;
                                s_lit.clear();
                                constexpr float kGlowReach = 700.f;
                                for (const auto& [id, g] : s_glow) {
                                    const float ox = g.tx - gx, oy = g.ty - gy;
                                    if (ox * ox + oy * oy > kGlowReach * kGlowReach) continue;
                                    for (const auto& l : g.v) {
                                        const bool lamp = l.size < 300.f;
                                        if (lamp && sky.night_blend < 0.03f) continue;
                                        float on = lamp ? sky.night_blend : 1.f;
                                        if (!l.var.empty()) on *= (std::clamp)(scenery_scripts.float_var(id, l.var), 0.f, 1.f);
                                        if (!(on > 0.05f)) continue;
                                        const float ex = l.x - gx, ey = l.y - gy, ez = l.z - gz;
                                        s_lit.push_back({ex * ex + ey * ey + ez * ez,
                                                         {l.x, l.y, l.z, l.dx, l.dy, l.dz, l.r * on, l.g * on, l.b * on, l.size}});
                                    }
                                }
                                const auto nearer = [](const Lit& p, const Lit& q) { return p.d2 < q.d2; };
                                if (s_lit.size() > kCoronaCap) {
                                    std::nth_element(s_lit.begin(), s_lit.begin() + kCoronaCap, s_lit.end(), nearer);
                                    s_lit.resize(kCoronaCap);
                                }
                                std::sort(s_lit.begin(), s_lit.end(), nearer);
                                for (const auto& l : s_lit) s_glow_lit.insert(s_glow_lit.end(), l.q.begin(), l.q.end());
                            }
                            static std::vector<float> s_corona_buf;
                            s_corona_buf.resize(kCoronaCap * 10);
                            std::size_t nco = 0;
                            if (omsi_bus && omsi_bus->oo) nco += oo_bus_coronas(omsi_bus->oo, s_corona_buf.data(), 64);
                            const std::size_t glows = s_glow_lit.size() / 10;
                            // (the vehicles first: the scenery has what they leave, 80 at least)
                            const std::size_t take = (std::min)(n_ai_lamps, kCoronaCap - (std::min)(glows, kGlowScenery) - nco);
                            if (take > 0) std::memcpy(s_corona_buf.data() + nco * 10, s_ai_lamps.data(), take * 10 * sizeof(float));
                            nco += take;
                            if (const std::size_t more = (std::min)(glows, kCoronaCap - nco); more > 0) {
                                float* at = s_corona_buf.data() + nco * 10;
                                std::memcpy(at, s_glow_lit.data(), more * 10 * sizeof(float));
                                // (the last ones there was room for fade: none pops in as the camera moves on)
                                const float* last = at + (more - 1) * 10;
                                float vx = 0.f, vy = 0.f, vz = 0.f;
                                camera.eye_position(vx, vy, vz);
                                const float edge = more < glows ? std::hypot(last[0] - vx, last[1] - vy, last[2] - vz) : 700.f;
                                for (std::size_t i = 0; i < more; ++i) {
                                    float* q = at + i * 10;
                                    const float d = std::hypot(q[0] - vx, q[1] - vy, q[2] - vz);
                                    const float fade = (std::clamp)((edge - d) / ((std::max)(edge, 1.f) * 0.2f), 0.f, 1.f);
                                    for (int c = 6; c < 9; ++c) q[c] *= fade;
                                }
                                nco += more;
                            }
                            renderer.set_vehicle_coronas(s_corona_buf.data(), static_cast<int>(nco), 1.f); // day too
                        }
                        // (the player's headlights light the road whenever they are on - by day too, as in OMSI:
                        //  Spot_Select >= 0; the AI cars' only at night)
                        const bool bus_spot_on = omsi_bus && omsi_bus->oo && oo_var(omsi_bus->oo, "Spot_Select", -1.f) >= 0.f;
                        // the vehicles' lit lamps light the same by day as at night (they are lit by their scripts)
                        (void)bus_spot_on;
                        {
                            constexpr std::size_t kLampCap = 240;
                            s_lamp_buf.resize(kLampCap * 10);
                            std::size_t nlamps = 0;
                            // (the bus: its headlights only - the [spotlight] its Spot_Select picks; see oo_bus_lamps)
                            if (omsi_bus && omsi_bus->oo) nlamps += oo_bus_lamps(omsi_bus->oo, s_lamp_buf.data(), 48);
                            const std::size_t n_bus_lamps = nlamps;
                            {
                                const std::size_t take = (std::min)(n_ai_lamps, kLampCap - nlamps);
                                if (take > 0)
                                    std::memcpy(s_lamp_buf.data() + nlamps * 10, s_ai_lamps.data(), take * 10 * sizeof(float));
                                nlamps += take;
                            }
                            const float lamp_k = 1.f;
                            int pools = 0;
                            float pool_xy[8][2]{}; // (the AI cars already given a beam: one per car)
                            for (std::size_t i = 0; i < nlamps; ++i) {
                                const float* q = &s_lamp_buf[i * 10];
                                if (i < n_bus_lamps) {
                                    // the player's bus: only the pool its headlight throws on the road, well ahead of
                                    // the bumper and low - no light at the lamp (in the body it lit the dash and cab),
                                    // and the pool lights neither the bus nor its saloon (interior = -1)
                                    // One beam for the bus from between its two lamps: a near pool and a wider, dimmer
                                    // far one - the light reaches ~45 m along the road (a pool's cut-off is six times
                                    // its core, inverse-square past it) with two lights, not one short pool per lamp.
                                    if (i != 0) continue;
                                    const float hl = std::hypot(q[3], q[4]);
                                    if (hl < 0.3f) continue;
                                    float cx = 0.f, cy = 0.f, cz = 0.f;
                                    for (std::size_t j = 0; j < n_bus_lamps; ++j) {
                                        cx += s_lamp_buf[j * 10 + 0];
                                        cy += s_lamp_buf[j * 10 + 1];
                                        cz += s_lamp_buf[j * 10 + 2];
                                    }
                                    cx /= static_cast<float>(n_bus_lamps);
                                    cy /= static_cast<float>(n_bus_lamps);
                                    cz /= static_cast<float>(n_bus_lamps);
                                    const float dxh = q[3] / hl, dyh = q[4] / hl;
                                    // (by day it needs more to show on sunlit asphalt; at night as before)
                                    const float bus_k = 1.f;
                                    const struct { float ahead, core, k; } beam[2] = {{10.f, 6.f, 0.62f}, {28.f, 9.f, 0.34f}};
                                    for (const auto& bm : beam) {
                                        SceneLightT p{};
                                        p.x = cx + dxh * bm.ahead;
                                        p.y = cy + dyh * bm.ahead;
                                        p.z = cz - 0.4f;
                                        p.range = bm.core;
                                        p.r = q[6] * bm.k;
                                        p.g = q[7] * bm.k;
                                        p.b = q[8] * bm.k;
                                        p.intensity = bus_k;
                                        p.interior = -1.f;
                                        s_all_lights.push_back(p);
                                    }
                                    continue;
                                }
                                // AI cars, the way driving games light their traffic: the lamps themselves are their
                                // coronas ([light_enh], set_vehicle_coronas above) and night maps - no scene light per
                                // lamp (every tail, brake and head lamp of up to 240 lamps in the light grid washed the
                                // night white and cost ~16 ms of GPU). Only the cars nearest the camera (the lamps come
                                // nearest car first) throw one dim pool of light on the road ahead of them: one per car,
                                // forward only, low, short.
                                const float hl = std::hypot(q[3], q[4]);
                                const bool head = hl > 0.5f && q[5] > -0.6f && q[6] > 0.6f && q[7] > 0.6f && q[8] > 0.45f;
                                // (the nearest 3 cars: a near pool and a wider, dimmer far one each - the beam reaches
                                //  ~40 m down the road for 6 lights in all; the grid bins them, a pixel loops only the
                                //  few that reach it)
                                constexpr int kAiPools = 3;
                                if (!head || pools >= kAiPools) continue; // (by day too: a lit headlight lights)
                                const float dxh = q[3] / hl, dyh = q[4] / hl;
                                bool same_car = false; // (its other headlight: one beam between them is enough)
                                for (int pi = 0; pi < pools && !same_car; ++pi) {
                                    const float ox = pool_xy[pi][0] - q[0], oy = pool_xy[pi][1] - q[1];
                                    same_car = ox * ox + oy * oy < 2.5f * 2.5f;
                                }
                                if (same_car) continue;
                                pool_xy[pools][0] = q[0];
                                pool_xy[pools][1] = q[1];
                                const struct { float ahead, core, k; } beam[2] = {{9.f, 5.5f, 0.32f}, {25.f, 8.f, 0.18f}};
                                for (const auto& bm : beam) {
                                    SceneLightT p{};
                                    p.x = q[0] + dxh * bm.ahead;
                                    p.y = q[1] + dyh * bm.ahead;
                                    p.z = q[2] - 0.3f;
                                    p.range = bm.core;
                                    p.r = q[6] * bm.k;
                                    p.g = q[7] * bm.k;
                                    p.b = q[8] * bm.k * 0.94f;
                                    p.intensity = lamp_k;
                                    s_all_lights.push_back(p);
                                }
                                ++pools;
                            }
                        }
                        for (const auto& l : s_obj_lights) {
                            if (s_all_lights.size() >= 512) break;
                            s_all_lights.push_back(l);
                        }
                        renderer.set_scene_lights(s_all_lights.empty() ? nullptr : s_all_lights.data(),
                                                  static_cast<int>(s_all_lights.size()),
                                                  // (under a rain deck the daylight comes from all the sky, not from the sun)
                                                  sky.ambient_scale * (1.f + 0.9f * s_rain_k * (1.f - sky.night_blend)));
                    }
                    // Intensity tracks solar elevation so hour/sun angle changes shading.
                    // rain weather (openOMSI-like): the light goes grey and soft, the air thick - eased in over ~15 s
                    {
                        static double s_rain_t = glfwGetTime();
                        const double nr = glfwGetTime();
                        const float dtr = static_cast<float>((std::min)(0.5, (std::max)(0.0, nr - s_rain_t)));
                        s_rain_t = nr;
                        const auto& wpr = omsi::sky::weather_preset(st.weather_id);
                        const float goal = wpr.precip == 1 ? (std::clamp)(0.4f + 0.6f * wpr.precip_intensity, 0.f, 1.f) : 0.f;
                        s_rain_k = goal > s_rain_k ? (std::min)(goal, s_rain_k + dtr / 15.f) : (std::max)(goal, s_rain_k - dtr / 30.f);
                    }
                    const float rain_k = s_rain_k;
                    const float elev = (std::max)(0.f, sky.elevation_deg);
                    const float sun_str = (1.f - 0.9f * rain_k) * // (heavy rain: hardly a shadow)
                        (std::min)(0.95f, elev / 18.f) * (std::max)(0.05f, 1.f - sky.night_blend * 0.92f);
                    float cam_x = 0.f, cam_y = 0.f, cam_z = 20.f;
                    camera.eye_position(cam_x, cam_y, cam_z);
                    renderer.set_camera_world_pos(cam_x, cam_y, cam_z);
                    // Render-only distance cull: bounded when the user leaves radius at 0 so the
                    // recorder does not draw/record far scenery+splines (big CPU/GPU saving).
                    // While editing a .sco we lift the distance cull so its rails never disappear.
                    // BeamNG culls only the object AABB against the frustum and clips at the far plane
                    // (LevelInfo.visibleDistance); it has no per-object distance cull. So in BeamNG mode the
                    // render cap IS the far plane, not the streaming radius: load_radius keeps limiting what
                    // is streamed/loaded, never what is drawn. draw.cpp still exempts huge meshes (>300 m)
                    // from both the distance and the size cull, and set_luna_far_plane() is kept >= this.
                    renderer.set_cull_max_distance(sco_path_edit.active ? 1.0e5f
                                                   : cfg.beamng ? bng_visible_distance
                                                   : (editor_visual_radius_m > 0.f ? editor_visual_radius_m : 450.f));
                    renderer.set_min_screen_size_pct(editor_ui_settings.min_screen_size_pct);
                    {
                        const float fx = camera.target_x - cam_x;
                        const float fy = camera.target_y - cam_y;
                        const float fz = camera.target_z - cam_z;
                        renderer.set_camera_view(fx, fy, fz, aspect, 0.25f * 3.14159265f);
                    }
                    // The moon: where the sun stood (age / 29.53 days) x 24 h earlier - new moon with the sun,
                    // full moon opposite it - lit by its phase. At night it is THE directional light: it
                    // lights and casts shadows (much fainter than the sun, cool), when it is up.
                    float moon_x = 0.f, moon_y = 0.f, moon_z = -1.f, moon_illum = 0.f;
                    {
                        // days since the new moon of 2000-01-06 18:14 UTC (synodic month 29.530589 d)
                        auto days_from_civil = [](int y, int m, int d) {
                            y -= m <= 2;
                            const int era = (y >= 0 ? y : y - 399) / 400;
                            const int yoe = y - era * 400;
                            const int doy2 = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
                            const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy2;
                            return era * 146097 + doe - 719468;
                        };
                        const double days = static_cast<double>(days_from_civil(st.sim_year, st.sim_month, st.sim_day) -
                                                                days_from_civil(2000, 1, 6)) +
                                            (static_cast<double>(st.sim_hour) - static_cast<double>(zone_h)) / 24.0 -
                                            18.23 / 24.0;
                        double age = std::fmod(days, 29.530589);
                        if (age < 0.0) age += 29.530589;
                        const double frac = age / 29.530589;
                        moon_illum = static_cast<float>(0.5 * (1.0 - std::cos(frac * 6.283185307)));
                        float mh = st.sim_hour - static_cast<float>(frac * 24.0);
                        while (mh < 0.f) mh += 24.f;
                        const int doy_m = omsi::sky::day_of_year(st.sim_month, st.sim_day);
                        const auto msky = omsi::sky::evaluate(doy_m, mh, s_lat, s_lon, zone_h, st.weather_id);
                        moon_x = msky.sun_x;
                        moon_y = msky.sun_y;
                        moon_z = msky.sun_z;
                    }
                    const float moon_up = (std::clamp)((moon_z - 0.02f) / 0.2f, 0.f, 1.f);
                    const float moon_str = 0.24f * (0.3f + 0.7f * moon_illum) * moon_up *
                                           (std::max)(0.f, 1.f - 0.85f * omsi::sky::weather_preset(st.weather_id).cover) *
                                           sky.night_blend;
                    // (test override OMSI_SHADOW_SIZE=<px>, 0 = no sun shadows: what the cascades cost the GPU)
                    static const int s_shadow_env = [] {
                        const char* e = std::getenv("OMSI_SHADOW_SIZE");
                        return e && *e ? std::atoi(e) : -1;
                    }();
                    const bool shadows_on = s_shadow_env == 0 ? false : st.show_sun_shadows;
                    {
                        // moving one or more .sco / .sli (G / R / length / radius / follow, group move, Shift+S,
                        // XYZ arrows, marquee paste): shadows are not recalculated until placed
                        const bool moving_mode = edit_mode == EditMode::Grab || edit_mode == EditMode::GrabLength ||
                                                 edit_mode == EditMode::GrabHeight || edit_mode == EditMode::Radius ||
                                                 edit_mode == EditMode::Rotate || edit_mode == EditMode::SplineFollow ||
                                                 edit_mode == EditMode::NewGrab || edit_mode == EditMode::NewFollow ||
                                                 edit_mode == EditMode::NewScoFollow;
                        const bool arrows_drag =
                            xyz_gizmo_hot && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
                        const bool moving = moving_mode || group_grab_active || group_rotate_active ||
                                            shift_s_move.active || arrows_drag ||
                                            marquee.phase == MarqueePhase::Placing;
                        renderer.set_shadow_updates_paused(moving);
                    }
                    const std::uint32_t shadows_size =
                        s_shadow_env > 0 ? static_cast<std::uint32_t>(s_shadow_env) : st.shadow_map_size;
                    {
                        omsi::GraphicsSettings gs = st.gfx;
                        gs.shadow_size = static_cast<int>(shadows_size);
                        // ("Mantener FPS": the reflections and the mirrors at longer intervals while the PC falls behind)
                        if (keep_now.reflect_every > 1) gs.reflect_every *= keep_now.reflect_every;
                        if (keep_now.mirror_slower > 1) {
                            const int mirror_was = gs.mirror_hz > 0 ? gs.mirror_hz : 60;
                            gs.mirror_hz = (std::max)((std::min)(10, mirror_was), mirror_was / keep_now.mirror_slower);
                        }
                        renderer.set_graphics_settings(gs); // (rebuilds only what changed)
                    }
                    if (moon_str > sun_str) {
                        renderer.set_sun_lighting(moon_x, moon_y, moon_z, moon_str * 0.62f, moon_str * 0.72f,
                                                  moon_str * 0.95f, shadows_on, shadows_size);
                    } else {
                        // the sun's colour by its height: the light crosses more air low over the horizon and
                        // comes in orange at sunrise / sunset, white at noon (it stayed one white all day)
                        const float lo = 1.f - (std::clamp)(sky.elevation_deg / 25.f, 0.f, 1.f);
                        const float k = lo * lo;
                        renderer.set_sun_lighting(sky.sun_x, sky.sun_y, sky.sun_z, sun_str, sun_str * (0.96f - 0.36f * k),
                                                  sun_str * (0.88f - 0.58f * k), shadows_on, shadows_size);
                    }
                    {
                        // Ajustes > Graficos > Distancia de sombras (0 = the visual radius)
                        const float csm_far = cfg.beamng ? bng_shadow_distance
                                              : st.shadow_distance_m > 0.f
                                                  ? st.shadow_distance_m
                                                  : (editor_visual_radius_m > 0.f ? editor_visual_radius_m : 300.f);
                        renderer.set_csm_far_distance(csm_far);
                        renderer.set_fog_scale(st.fog_enabled ? 1.f + 2.5f * rain_k : 0.f); // (rain: denser air)
                    }
                    renderer.set_clear_color(sky.sky_r, sky.sky_g, sky.sky_b);
                    // OpenOMSI-style gradient dome: zenith from sky RGB, warmer/brighter horizon + sun disk.
                    const float dusk = sky.sky_w_dusk;
                    const float night = sky.sky_w_night;
                    const float zen_r = sky.sky_r * (1.f - 0.35f * night);
                    const float zen_g = sky.sky_g * (1.f - 0.35f * night);
                    const float zen_b = sky.sky_b * (1.f - 0.25f * night);
                    const float hor_r = (std::min)(1.f, sky.sky_r * 1.15f + 0.35f * dusk + 0.08f * night);
                    const float hor_g = (std::min)(1.f, sky.sky_g * 1.05f + 0.18f * dusk + 0.06f * night);
                    const float hor_b = (std::min)(1.f, sky.sky_b * 0.95f + 0.05f * dusk + 0.12f * night);
                    // rain: zenith and horizon go to a darker grey (the cloud deck)
                    auto rain_grey = [&](float r, float g, float b, float* o) {
                        const float l = 0.3f * r + 0.59f * g + 0.11f * b;
                        const float m = 0.7f * rain_k, dk = 1.f - 0.25f * rain_k;
                        o[0] = (r + (l - r) * m) * dk;
                        o[1] = (g + (l - g) * m) * dk;
                        o[2] = (b + (l - b) * m) * dk;
                    };
                    float zen_rg[3], hor_rg[3];
                    rain_grey(zen_r, zen_g, zen_b, zen_rg);
                    rain_grey(hor_r, hor_g, hor_b, hor_rg);
                    const float sun_i =
                        (std::max)(0.05f, sun_str * (1.f - night * 0.85f) + dusk * 0.55f);
                    renderer.set_sky_visuals(zen_rg[0], zen_rg[1], zen_rg[2], hor_rg[0], hor_rg[1], hor_rg[2], sky.sun_x, sky.sun_y,
                                             sky.sun_z, 1.f, 0.92f + 0.08f * dusk, 0.65f + 0.2f * dusk, sun_i,
                                             true);
                    {
                        // OMSI environment (himmel day/dusk/night, clouds, stars, sun/moon, weather preset).
                        const auto& wp = omsi::sky::weather_preset(st.weather_id);
                        omsi::gfx::dx12::HelloO3dRenderer::SkyEnvironment env{};
                        env.asset_root = cfg.omsi_root;
                        env.sun_dir[0] = sky.sun_x;
                        env.sun_dir[1] = sky.sun_y;
                        env.sun_dir[2] = sky.sun_z;
                        // Sun colour warms toward orange as it nears the horizon (sunrise / sunset).
                        const float warm = 1.f - (std::max)(0.f, (std::min)(1.f, sky.elevation_deg / 20.f));
                        env.sun_color[0] = 1.f;
                        env.sun_color[1] = 0.96f - 0.51f * warm;
                        env.sun_color[2] = 0.90f - 0.72f * warm;
                        env.sun_intensity = sky.elevation_deg > -1.f ? sun_i : 0.f;
                        // the moon disk where its light comes from (see the moon above)
                        const float ml = (std::max)(1e-4f, std::sqrt(moon_x * moon_x + moon_y * moon_y + moon_z * moon_z));
                        env.moon_dir[0] = moon_x / ml;
                        env.moon_dir[1] = moon_y / ml;
                        env.moon_dir[2] = moon_z / ml;
                        env.moon_intensity = sky.night_blend * 0.8f * (0.35f + 0.65f * moon_illum);
                        env.day_w = sky.sky_w_day;
                        env.dusk_w = sky.sky_w_dusk;
                        env.night_w = sky.sky_w_night;
                        env.sun_alt_deg = sky.elevation_deg;
                        env.star_brightness = sky.night_blend;
                        env.lst_rad = sky.lst_rad;
                        env.lat_rad = sky.lat_rad;
                        env.cloud_cover = wp.cover;
                        env.cloud_type = static_cast<int>(wp.cloud_type);
                        env.cloud_base_m = wp.cloud_base_m;
                        env.cloud_wind_to_rad = (wp.wind_from_deg + 180.f) * 3.14159265f / 180.f;
                        env.cloud_wind_speed = wp.wind_mps;
                        const float lit = (std::max)(0.f, (std::min)(1.f, (sky.elevation_deg + 6.f) / 16.f));
                        env.cloud_brightness = (0.2f + 0.8f * lit) * (wp.precip != 0 ? 0.75f : 1.f);
                        env.fog_rgb[0] = hor_rg[0];
                        env.fog_rgb[1] = hor_rg[1];
                        env.fog_rgb[2] = hor_rg[2];
                        const float fog_k = panel.imgui_state().fog_enabled ? 1.f : 0.f; // (Vista > Niebla)
                        env.fog_density = fog_k * 3.f / (std::max)(1.f, wp.fog_range_m);
                        env.haze = fog_k * (std::min)(0.6f, 150.f / (std::max)(1.f, wp.fog_range_m));
                        env.fog_density *= 1.f + 1.5f * rain_k;
                        env.haze = (std::min)(0.75f, env.haze + fog_k * 0.25f * rain_k);
                        env.precip_type = wp.precip;
                        env.precip_intensity = wp.precip_intensity;
                        bus_weather_type = static_cast<float>(wp.precip);
                        bus_air_temp = wp.temp_c;
                        bus_air_dew = wp.dew_c;
                        bus_air_wind[0] = std::sin(env.cloud_wind_to_rad) * wp.wind_mps;
                        bus_air_wind[1] = std::cos(env.cloud_wind_to_rad) * wp.wind_mps;
                        bus_weather_rate = wp.precip != 0 ? wp.precip_intensity : 0.f;
                        // orbit view from up high: the rain falls round the point looked at (on the ground), a
                        // wider column the farther the camera; close / walking / driving: round the eye as before
                        env.precip_center_on = false;
                        if (!camera.fly_mode && !omsi_bus && camera.radius > 25.f) {
                            env.precip_center_on = true;
                            env.precip_center[0] = camera.target_x;
                            env.precip_center[1] = camera.target_y;
                            env.precip_center[2] = camera.target_z;
                            env.precip_radius = (std::clamp)(camera.radius * 0.6f, 25.f, 120.f);
                        }
                        // the player's bus keeps the rain out (it fell through the roof onto the dashboard)
                        env.shelter_on = false;
                        if (omsi_bus) {
                            const auto& sb = *omsi_bus;
                            DirectX::XMMATRIX body = omsi_object_rotation_matrix(sb.heading_deg, sb.pitch_deg, sb.roll_deg) *
                                                     DirectX::XMMatrixTranslation(sb.x, sb.y, sb.z);
                            if (sb.oo) {
                                DirectX::XMFLOAT4X4 m{};
                                std::memcpy(&m, sb.oo_body, sizeof(m));
                                body = DirectX::XMLoadFloat4x4(&m);
                            }
                            DirectX::XMFLOAT3 c{}, f{};
                            DirectX::XMStoreFloat3(&c, DirectX::XMVector3TransformCoord(
                                DirectX::XMVectorSet(sb.doc.bbox_center_x, sb.doc.bbox_offset_y, sb.doc.bbox_center_z, 1.f), body));
                            DirectX::XMStoreFloat3(&f, DirectX::XMVector3TransformNormal(DirectX::XMVectorSet(0.f, 1.f, 0.f, 0.f), body));
                            const float fl = std::sqrt(f.x * f.x + f.y * f.y);
                            if (fl > 1e-4f) {
                                env.shelter_on = true;
                                env.shelter_c[0] = c.x;
                                env.shelter_c[1] = c.y;
                                env.shelter_c[2] = c.z;
                                env.shelter_half[0] = sb.doc.bbox_half_x;
                                env.shelter_half[1] = sb.doc.bbox_half_y;
                                env.shelter_half[2] = sb.doc.bbox_half_z;
                                env.shelter_fwd[0] = f.x / fl;
                                env.shelter_fwd[1] = f.y / fl;
                            }
                        }
                        // Light shafts sample the CSM, so they follow the sun-shadow toggle.
                        env.god_ray_strength = st.show_sun_shadows ? sun_str : 0.f;
                        // OMSI_SHAFT_PLUS=1 forces Plus for testing without changing the saved cfg.
                        static const char* const shaft_env = std::getenv("OMSI_SHAFT_PLUS");
                        env.shaft_plus = st.shaft_plus || (shaft_env && shaft_env[0] == '1');
                        static const char* const shaft_dbg = std::getenv("OMSI_SHAFT_DEBUG");
                        env.shaft_debug = shaft_dbg && shaft_dbg[0] == '1';
                        {
                            // the terrain under the EYE (the camera's ground_z is the look target's)
                            float gx_e = 0.f, gy_e = 0.f, gz_e = 0.f;
                            camera.eye_position(gx_e, gy_e, gz_e);
                            const auto eye_gz = sample_terrain_editor_xy_opt(gx_e, gy_e);
                            env.ground_z = eye_gz ? *eye_gz : gz_e - 2.f;
                        }
                        renderer.set_sky_environment(env);
                        {
                            // wet roads: soaked in ~20 s of rain, dry in ~90 s after it stops (per frame, no work)
                            static float s_wet = 0.f;
                            static double s_wet_t = glfwGetTime();
                            const double now_w = glfwGetTime();
                            const float dtw = static_cast<float>((std::min)(0.5, (std::max)(0.0, now_w - s_wet_t)));
                            s_wet_t = now_w;
                            const float goal = (st.wet_roads && env.precip_type == 1) ? (std::clamp)(env.precip_intensity * 1.4f, 0.f, 1.f) : 0.f;
                            s_wet = goal > s_wet ? (std::min)(goal, s_wet + dtw / 20.f) : (std::max)(goal, s_wet - dtw / 90.f);
                            if (!st.wet_roads) s_wet = 0.f;
                            renderer.set_rain_wetness(street_water_frame(env.precip_type == 1 ? env.precip_intensity : 0.f, s_wet)); // (mod_street_water)
                        }
                    }
                }
                // the drag's deferred preview remeshes (chain tail) catch up within this frame's budget, then reset
                if (!preview_remesh_deferred.empty()) {
                    const std::vector<std::int32_t> ids(preview_remesh_deferred.begin(), preview_remesh_deferred.end());
                    for (const auto id : ids) {
                        if (preview_remesh_n >= 2 && preview_remesh_ms > 5.0) break;
                        map::SplineInst* sp = nullptr;
                        for (auto& x : edit_splines)
                            if (x.id == id) { sp = &x; break; }
                        if (sp) (void)remesh_spline_one(*sp, true, false);
                        else preview_remesh_deferred.erase(id);
                    }
                }
                preview_remesh_ms = 0.0;
                preview_remesh_n = 0;
                renderer.render();
                ui::second::present(); // the second monitor's window, if there is one
                static int s_pictures = 0; // (the driver compiles and uploads for a while after the first one)
                if (s_pictures < 90 && ++s_pictures == 90) gfx::gpu::start_ready();
                // What did not start (now or the time before), said once, over the picture it does have.
                if (static bool s_told = false; s_pictures == 90 && boot_hidden_frames == 0 && !std::exchange(s_told, true)) {
                    std::string what;
                    for (const auto& n : gfx::gpu::take_news()) what += (what.empty() ? "" : ", ") + n;
                    if (!what.empty()) {
                        const std::string card = gfx::gpu::card_in_use();
                        undo_toast_title = omsi::ui::i18n::tr_lit("La placa de video falló al iniciar");
                        undo_toast_detail = what + ". " + omsi::ui::i18n::tr_lit("Ahora se usa: ") + gfx::backend::label(gfx::backend::active()) +
                                            (card.empty() ? "" : " (" + card + ")") + ". " + omsi::ui::i18n::tr_lit("Se cambia en Ajustes > Gráficos.");
                        undo_toast_until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
                        panel.set_status(undo_toast_title + ": " + undo_toast_detail);
                        log::warn("GFX_GPU: told the user: " + undo_toast_detail);
                    }
                }
                // A single tile came in and the map has more: said, with the way out (there is nothing to walk to from it).
                if (static bool s_seen = false; !s_seen && !cfg.beamng && s_pictures == 90 && boot_hidden_frames == 0 && !stream_busy() &&
                                                std::chrono::steady_clock::now() > undo_toast_until) {
                    s_seen = true;
                    if (world.tiles().size() == 1 && cfg.global.tiles.size() > 1) {
                        undo_toast_title = omsi::ui::i18n::tr_lit("Sólo se cargó una tesela");
                        undo_toast_detail = omsi::ui::i18n::tr_lit("Las de alrededor no existen o no se pudieron leer. Elegí otro punto de entrada para ir al resto del mapa.");
                        undo_toast_until = std::chrono::steady_clock::now() + std::chrono::seconds(15);
                        panel.set_status(undo_toast_title + ". " + undo_toast_detail);
                        log::warn("editor: only tile (" + std::to_string(tile_gx) + "," + std::to_string(tile_gy) + ") of " +
                                  std::to_string(cfg.global.tiles.size()) + " is in, entry " + std::to_string(cfg.entry_index));
                    }
                }
            } catch (const std::exception& ex) {
                const double t_now = glfwGetTime();
                render_lost_n = t_now - render_lost_last > 2.0 ? 1 : render_lost_n + 1;
                if (render_lost_n == 1) render_lost_from = t_now;
                render_lost_last = t_now;
                if (render_lost_n <= 5 || render_lost_n % 200 == 0) log::error(std::string("renderer.render: ") + ex.what());
                // The card's driver started again (or the card ran out of time): no frame will work any more. The edits are in
                // their copy by now (pump_keep_edits goes on without the picture); the editor starts again and offers them.
                if (std::string_view(ex.what()).starts_with("Present") && render_lost_n >= 30 && t_now - render_lost_from > 6.0 &&
                    (!keep_round || t_now - render_lost_from > 25.0)) {
                    log::error("renderer.render: the graphics device is gone, the editor starts again");
                    if (gfx::backend::relaunch_same()) TerminateProcess(GetCurrentProcess(), 0);
                }
                static int s_failed = 0;
                if (gfx::gpu::starting() && ++s_failed == 5 && gfx::gpu::start_failed(ex.what())) TerminateProcess(GetCurrentProcess(), 0);
            } catch (...) {
                log::error("renderer.render: unknown exception");
            }
            // (outside the try: a frame that failed counts too, or the window would never appear)
            if (boot_hidden_frames == 2 && !boot_wait.over) {
                auto& w = boot_wait;
                const auto now = std::chrono::steady_clock::now();
                if (w.since == std::chrono::steady_clock::time_point{}) w.since = w.moved = now;
                w.placed = w.placed || !stream_busy();
                const std::size_t things = !w.placed && stream_i < stream_new_objects.size() ? stream_new_objects.size() - stream_i : 0;
                const std::size_t left = things + async_remesh_open.size();
                if (left < w.least) w.least = left, w.moved = now;
                w.most = (std::max)(w.most, left);
                const auto secs = [&](auto t) { return std::chrono::duration<double>(now - t).count(); };
                const bool in = w.placed && left == 0;
                if (in && w.all_in == std::chrono::steady_clock::time_point{}) w.all_in = w.moved = now;
                const std::size_t pictures = renderer.late_texture_count();
                // (the last of two in a hundred, on a slow disk: they come in with the map already seen)
                const bool few = left * 50 < w.most && secs(w.moved) > 3;
                w.over = (in && (pictures == 0 || secs(w.all_in) > 20)) || few || secs(w.moved) > 20 || secs(w.since) > 180;
                if (w.over)
                    log::info("boot window: shown after " + std::to_string(secs(w.since)) + " s of waiting for " + std::to_string(w.most) +
                              " streets and objects, " + std::to_string(left) + " still to come, " + std::to_string(pictures) + " textures");
                else
                    report_boot(0.86f + 0.13f * (1.f - static_cast<float>(left) / static_cast<float>((std::max)(w.most, std::size_t{1}))),
                                omsi::ui::i18n::tr_lit("Colocando calles y objetos: ") + std::to_string(w.most - left) + " / " + std::to_string(w.most));
            }
            if (boot_hidden_frames > 0 && (boot_hidden_frames != 2 || boot_wait.over)) {
                const HWND hwnd_boot = glfwGetWin32Window(window);
                --boot_hidden_frames;
                if (boot_hidden_frames == 1) {
                    // shown with its picture already presented, and cloaked for one frame more: what the first
                    // show changes (size, focus) is drawn before anybody sees it
                    omsi::ui::dark::cloak(hwnd_boot, true);
                    glfwShowWindow(window);
                } else if (boot_hidden_frames == 0) {
                    omsi::ui::dark::cloak(hwnd_boot, false);
                    omsi::ui::dark::to_front(hwnd_boot);
                    report_boot(1.f, omsi::ui::i18n::tr_lit("Listo"));
                    cfg.boot_progress = {};
                }
            }
            if (g_editor_frame_id <= 2) omsi::crash_report::note("frame load: post_render");
        }
        {
            auto _watch_post_render = main_watchdog.phase("post_render");
            auto _perf = frame_profiler.scope(MapEditorFrameProfiler::PostRender);
            // Marquee rect is drawn as screen-space GPU overlay (GDI cannot paint over DX12 flip).
            ++frames;
            if (cfg.sa_entry_hop_test) {
                auto hop_to_entry = [&](const std::size_t ep_i, const std::string_view tag) {
                    if (ep_i >= cfg.global.entrypoints.size()) return;
                    teleport_camera_to_entrypoint(cfg.global.entrypoints[ep_i], tag.data());
                    log::info(std::string("saHopTest teleport ") + std::string(tag) + " ep=" + std::to_string(ep_i));
                    audit_sa_watch(cfg.sa_watch_id, tag);
                };
                if (frames == 600) audit_sa_watch(cfg.sa_watch_id, "boot");
                else if (frames == 900 && cfg.global.entrypoints.size() > 1) hop_to_entry(1, "to_ep1");
                else if (frames == 2400) hop_to_entry(0, "back_ep0");
                else if (frames == 3600) audit_sa_watch(cfg.sa_watch_id, "final");
                if (frames >= 4200) glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            if (cfg.max_frames > 0 && frames >= cfg.max_frames) glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
        {
            auto _watch_end = main_watchdog.phase("frame.end_profiling_and_diag");
            // (the frame's time is closed when the next one starts: loop_01)
            // Diagnostics: CAM_HITCH (tirón al orbitar/zoom) + MEM60 (RAM que crece sin techo).
            {
                const bool cam_held = (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) ||
                                      (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS);
                static double s_frame_ms = 0.0;
                static auto s_prev = std::chrono::steady_clock::now();
                const auto now_diag = std::chrono::steady_clock::now();
                s_frame_ms = std::chrono::duration<double, std::milli>(now_diag - s_prev).count();
                s_prev = now_diag;
                if (cam_held && s_frame_ms > 22.0) {
                    static int s_hitch_n = 0;
                    if (s_hitch_n < 40 || (s_hitch_n % 30) == 0) {
                        log::warn("CAM_HITCH ms=" + std::to_string(s_frame_ms) +
                                  " rmb=" + std::to_string(glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) +
                                  " mmb=" + std::to_string(glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS) +
                                  " stream=" + std::to_string(static_cast<int>(stream_phase)) +
                                  " cam_undo=" + std::to_string(camera_undo_stack.size()) +
                                  " chunks=" + std::to_string(renderer.chunk_count()) +
                                  " places=" + std::to_string(scene_places.size()));
                    }
                    ++s_hitch_n;
                }
                // (once in 60 pictures each, never two of them in the same one)
                if ((frames % 60) == 21) {
                    const auto vm = gfx::dx12::texture_memory();
                    log::info("VRAM used_mb=" + std::to_string(vm.used_mb) + " budget_mb=" + std::to_string(vm.budget_mb) +
                              " tex_blocks=" + std::to_string(vm.blocks) + " spare=" + std::to_string(vm.spare));
                }
                if ((frames % 60) == 41) log::info(frame_profiler.fps.summary_line());
                if ((frames % 60) == 1) {
                    std::size_t alive_sc = 0, dead_sc = 0;
                    for (const auto& sp : scene_places) {
                        if (sp.alive) ++alive_sc;
                        else ++dead_sc;
                    }
                    const auto rd = renderer.resource_diag();
                    std::uint64_t working = 0, private_bytes = 0;
#if defined(_WIN32)
                    PROCESS_MEMORY_COUNTERS_EX pmc{};
                    if (GetProcessMemoryInfo(GetCurrentProcess(),
                                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
                        working = static_cast<std::uint64_t>(pmc.WorkingSetSize);
                        private_bytes = static_cast<std::uint64_t>(pmc.PrivateUsage);
                    }
#endif
                    static std::uint64_t s_prev_priv = 0;
                    const std::int64_t dpriv = static_cast<std::int64_t>(private_bytes) -
                                              static_cast<std::int64_t>(s_prev_priv);
                    s_prev_priv = private_bytes;
                    log::info("MEM60 ws_mb=" + std::to_string(working / (1024ull * 1024ull)) +
                              " priv_mb=" + std::to_string(private_bytes / (1024ull * 1024ull)) +
                              " dpriv_mb=" + std::to_string(dpriv / (1024ll * 1024ll)) +
                              " chunks=" + std::to_string(rd.chunks) +
                              " gpu=" + std::to_string(rd.chunks_with_gpu) +
                              " srv=" + std::to_string(rd.srv_next) +
                              " tex_cache=" + std::to_string(rd.texture_cache) +
                              " tex_slots=" + std::to_string(rd.tex_slots) +
                              " scratch=" + std::to_string(rd.upload_scratch) +
                              " pick_mb=" + std::to_string(rd.pick_bytes / (1024ull * 1024ull)) +
                              " sco_cache=" + std::to_string(sco::sco_cache_size()) +
                              " x_cache=" + std::to_string(xfile::x_mesh_cache_size()) +
                              " scene_alive=" + std::to_string(alive_sc) +
                              " scene_dead=" + std::to_string(dead_sc) +
                              " edit_obj=" + std::to_string(edit_objects.size()) +
                              " stream=" + std::to_string(static_cast<int>(stream_phase)) +
                              " cam_undo=" + std::to_string(camera_undo_stack.size()));
                }
            }
        }
    }

    speed_test_restore(); // (closed in the middle of it: the settings saved below are the user's)
    ui::g_speed_test = {};
    const bool switch_map = cfg.switch_map_out && !cfg.switch_map_out->empty();
    {
        std::scoped_lock settings_lock(ui_settings_writer.mu, geo_settings_writer.mu);
        ++ui_settings_writer.asked; // (what a worker still had to write is older than this)
        ++geo_settings_writer.asked;
        map::save_editor_geo_settings(cfg.global.root, geo_settings);
        // BUGFIX (settings "always reset"): this used to save a default-constructed EditorUiSettings that
        // collect_ui_settings() only partly fills, so every exit / map switch wrote tile radius=1, visual
        // radius=300, min screen 6 %, VSync on, union/grad defaults... over the user's choices. Collect into
        // the live settings instead so the Options-dialog fields (not in the panel state) survive.
        panel.collect_ui_settings(editor_ui_settings);
        editor_ui_settings.editor_tile_radius = editor_tile_radius;
        editor_ui_settings.editor_visual_radius_m = editor_visual_radius_m;
        if (!panel.imgui_state().gfx.vrr) editor_ui_settings.vsync = renderer.vsync(); // (else off whatever was chosen)
        map::save_editor_ui_settings(cfg.global.root, editor_ui_settings);
    }
    // only tiles with edits: rewriting every loaded tile changed files nobody touched, and the edit copy is
    // compared with the map on exit to offer saving what really changed
    stream_join_bg_list_jobs(); // (the lists may be out with the streaming's worker: the tiles would be written empty)
    keep_wait();
    if (!dirty_tile_keys.empty()) {
        mark_tiles_that_trade();
        collect_away_tiles();
        for (auto& tile : away_save) sync_and_write_tile(*tile);
    }
    for (auto& tile : world.tiles_mut())
        if (dirty_tile_keys.count(tile_dirty_key(tile.grid_x, tile.grid_y))) sync_and_write_tile(tile);
    {
        std::scoped_lock lock(spline_env_job.mutex);
        spline_env_job.running = false;
    }
    if (spline_env_job.worker.joinable()) spline_env_job.worker.join();
    async_remesh_join();
    stream_join_cpu_workers();
    if (dtm_job && dtm_job->thread.joinable()) dtm_job->thread.join();
    dtm_job.reset();
    if (aerial_job && aerial_job->thread.joinable()) aerial_job->thread.join();
    aerial_job.reset();
    // Text-texture bake jobs capture texttex_async_mu / texttex_bake_ready / texttex_bake_inflight BY REFERENCE: they
    // must finish before this function's locals are destroyed, or a worker touches freed memory (AV after
    // "editor exit ok"). Bounded wait: a bake is a few ms.
    {
        const auto t0 = std::chrono::steady_clock::now();
        for (;;) {
            {
                std::lock_guard<std::mutex> lk(texttex_async_mu);
                if (texttex_bake_inflight.empty()) break;
            }
            if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(10)) {
                log::warn("editor exit: text-texture bakes still running after 10 s: " + omsi::JobSystem::global().busy_report());
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    if (hand_cursor) glfwDestroyCursor(hand_cursor);
    pad_link.stop(); // (the wheel is let go while its window is still there)
    editor_log::shutdown();
    glfwHideWindow(window); // (without its swap chain the window is blank: gone before the renderer is)
    imgui_overlay.shutdown();
    ultralight_overlay.shutdown();
    panel.close();
    renderer.shutdown();
    if (switch_map) { // the meshes of the map left behind would stay in memory next to the new map's
        const auto t0 = std::chrono::steady_clock::now();
        for (;;) { // (a worker still reading one would call it ready after it is gone)
            {
                std::lock_guard<std::mutex> lk(s_o3d_assets.mu);
                if (s_o3d_assets.inflight.empty()) {
                    const std::size_t mb = o3d::prepared_vertex_cache().bytes() >> 20;
                    s_o3d_assets.ready.clear();
                    o3d::prepared_vertex_cache().clear();
                    sco::forget_sco_faces();
                    o3d::invalidate_mapped_cache();
                    xfile::invalidate_x_mesh_cache();
                    log::info("map left: " + std::to_string(mb) + " MB of meshes freed");
                    break;
                }
            }
            if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(3)) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    if (spike_prof) {
        spike_prof->stop = true;
        Sleep(10);
    }
    if (!switch_map) omsi::bus_catalog::closing = true;
    // the pool's jobs read tables that go when the program ends (what kinds of object a tile needs, their meshes)
    if (!switch_map && !omsi::JobSystem::global().abandon(std::chrono::seconds(8)))
        log::warn("editor exit: a job is still running after 8 s: " + omsi::JobSystem::global().busy_report());
    log::info("editor exit ok frames=" + std::to_string(frames) + (switch_map ? " switch_map" : ""));
    if (cfg.test_spline_creator || !cfg.spline_creator_test_ok) return cfg.spline_creator_test_ok ? 0 : 102;
    return switch_map ? 100 : 0;
