    // Make mesh: ready-made shapes (Shift+A), and an outline traced over the ground / the aerial (P) that becomes a
    // building's walls. Included by mod_mesh_sco.inc.cpp before the overlays.
    struct ShapeLast {
        bool on = false;
        editor::MeshShapeOpt opt;
        float x = 0.f, y = 0.f, z = 0.f, yaw = 0.f;
        std::uint64_t rev = 0; // the mesh right after it was added
    };
    ShapeLast shape_last;
    bool shape_menu_req = false;
    float shape_menu_x = 0.f, shape_menu_y = 0.f; // where it goes: under the mouse when the menu opened
    struct MeshTrace {
        bool on = false;
        std::vector<std::array<float, 3>> pts;
        std::string num; // typed length of the next side
    };
    MeshTrace mesh_trace;

    auto shape_name = [](int k) -> const char* {
        const char* const n[editor::kMeshShapes] = {
        omsi::ui::i18n::tr_lit("Plano"),  omsi::ui::i18n::tr_lit("Cubo"), omsi::ui::i18n::tr_lit("Círculo"),
        omsi::ui::i18n::tr_lit("Esfera"), omsi::ui::i18n::tr_lit("Cilindro"), omsi::ui::i18n::tr_lit("Cono"),
        omsi::ui::i18n::tr_lit("Aro"),    omsi::ui::i18n::tr_lit("Techo a dos aguas"), omsi::ui::i18n::tr_lit("Techo a cuatro aguas"),
        omsi::ui::i18n::tr_lit("Rampa"),  omsi::ui::i18n::tr_lit("Escalera"), omsi::ui::i18n::tr_lit("Arco")};
        return n[k];
    };

    // the ground under the mouse
    auto mesh_ground_at = [&](float mx, float my, float fw, float fh, float& x, float& y, float& z) -> bool {
        const auto h = camera.hit_ground_xy(mx, my, fw, fh);
        if (!h) return false;
        x = h->x;
        y = h->y;
        z = sample_terrain_editor_xy(x, y);
        return true;
    };
    auto mesh_select_new = [&](std::size_t v0, std::size_t f0) {
        mesh_edit.sel_verts.clear();
        mesh_edit.sel_edges.clear();
        mesh_edit.sel_faces.clear();
        mesh_edit.src_sel.clear();
        for (std::size_t i = f0; i < mesh_edit.faces.size(); ++i) {
            mesh_edit.sel_faces.insert(static_cast<int>(i));
            const auto f = mesh_edit.faces[i];
            mesh_ensure_edge(f.i0, f.i1);
            mesh_ensure_edge(f.i1, f.i2);
            mesh_ensure_edge(f.i2, f.i0);
        }
        (void)v0;
        mesh_edit.pick = MeshEdit::Pick::Faces;
        mesh_hover_clear();
        mesh_debug_invariants();
        mesh_refresh_preview();
    };
    auto mesh_add_shape = [&](const editor::MeshShapeOpt& opt, float x, float y, float z, float yaw) {
        if (mesh_xform.active) mesh_xform_cancel();
        mesh_geo_cap();
        const auto s = editor::make_mesh_shape(opt);
        const auto v0 = mesh_edit.verts.size(), f0 = mesh_edit.faces.size();
        const float c = std::cos(yaw), n = std::sin(yaw);
        for (const auto& p : s.v) {
            MeshVert v{};
            v.x = x + p[0] * c - p[1] * n;
            v.y = y + p[0] * n + p[1] * c;
            v.z = z + p[2];
            mesh_edit.verts.push_back(v);
        }
        const int b = static_cast<int>(v0);
        for (const auto& t : s.t) mesh_edit.faces.push_back(mesh_new_face(b + t[0], b + t[1], b + t[2], mesh_edit.tex_sel));
        mesh_select_new(v0, f0);
        shape_last = {true, opt, x, y, z, yaw, mesh_edit.rev};
        panel.set_status(std::string(shape_name(opt.kind)) + omsi::ui::i18n::tr_lit(": G mueve, S escala, las medidas en el panel"));
    };
    // the shape just added can still be changed while nothing else has been done to the mesh
    auto mesh_shape_editable = [&]() {
        // (by the mesh's own number: the count of steps stops growing when the history is full, and after a move the
        //  measures took back the move and left two shapes)
        return shape_last.on && !mesh_xform.active && mesh_edit.rev == shape_last.rev &&
               std::any_of(mesh_edit.undo.begin(), mesh_edit.undo.end(), [](const MeshSnap& u) { return !u.sel; });
    };
    auto mesh_shape_redo = [&]() {
        const auto keep = shape_last;
        while (!mesh_edit.undo.empty() && mesh_edit.undo.back().sel) mesh_edit.undo.pop_back(); // (what was picked since)
        mesh_cap_drop();
        mesh_add_shape(keep.opt, keep.x, keep.y, keep.z, keep.yaw);
    };
    auto mesh_shape_spot = [&](float& x, float& y, float& z) {
        x = camera.target_x;
        y = camera.target_y;
        z = sample_terrain_editor_xy(x, y);
    };

    // ---- outline ----
    auto mesh_trace_cancel = [&]() {
        mesh_trace.on = false;
        mesh_trace.pts.clear();
        mesh_trace.num.clear();
    };
    // where the next corner goes; close: on the first one again
    auto mesh_trace_point = [&](float mx, float my, float fw, float fh, const float* wvp, std::array<float, 3>& p, int& kind) -> bool {
        kind = 0; // 1 a corner of the mesh, 2 closes, 3 square to the side before, 4 in line with the first corner
        if (!mesh_ground_at(mx, my, fw, fh, p[0], p[1], p[2])) return false;
        auto near_px = [&](float x, float y, float z) {
            float sx = 0.f, sy = 0.f;
            return world_to_screen(x, y, z, 0, 0, fw, fh, wvp, sx, sy) && std::hypot(sx - mx, sy - my) < 13.f;
        };
        const auto& q = mesh_trace.pts;
        if (q.size() >= 3 && mesh_trace.num.empty() && near_px(q[0][0], q[0][1], q[0][2])) {
            p = q[0];
            kind = 2;
            return true;
        }
        if (mesh_trace.num.empty())
            for (const auto& v : mesh_edit.verts)
                if (near_px(v.x, v.y, v.z)) {
                    p = {v.x, v.y, v.z};
                    kind = 1;
                    return true;
                }
        const bool free = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        if (!q.empty()) {
            const auto& a = q.back();
            float dx = p[0] - a[0], dy = p[1] - a[1];
            float len = std::hypot(dx, dy);
            if (q.size() >= 2 && !free && len > 0.05f) {
                // houses are square: the side turns by 90 degrees when it is close to it
                const auto& b = q[q.size() - 2];
                const float base = std::atan2(a[1] - b[1], a[0] - b[0]);
                const float ang = std::atan2(dy, dx), step = 3.14159265f * 0.5f;
                const float want = base + std::round((ang - base) / step) * step;
                if (std::fabs(ang - want) < 0.21f) {
                    const float ux = std::cos(want), uy = std::sin(want);
                    len = dx * ux + dy * uy;
                    // and it ends in front of the first corner
                    if (q.size() >= 3) {
                        const float e = (q[0][0] - a[0]) * ux + (q[0][1] - a[1]) * uy;
                        if (std::fabs(e - len) < 0.45f) len = e, kind = 4;
                    }
                    dx = ux * len;
                    dy = uy * len;
                    if (kind == 0) kind = 3;
                }
            }
            const float grid = mesh_edit.snap_mode == 4 ? mesh_edit.grid_m : 0.f;
            float want_len = len;
            if (!mesh_trace.num.empty()) want_len = static_cast<float>(std::atof(mesh_trace.num.c_str()));
            else if (grid > 0.f && kind != 4) want_len = std::round(len / grid) * grid;
            if (len > 1e-4f && want_len > 1e-4f) {
                dx *= want_len / len;
                dy *= want_len / len;
            }
            p[0] = a[0] + dx;
            p[1] = a[1] + dy;
            p[2] = sample_terrain_editor_xy(p[0], p[1]);
        }
        return true;
    };
    auto mesh_trace_finish = [&]() {
        auto pts = mesh_trace.pts;
        if (pts.size() < 3) {
            panel.set_status(omsi::ui::i18n::tr_lit("Contorno: marcá al menos 3 esquinas"));
            return;
        }
        mesh_trace_cancel();
        double area = 0.0;
        float z = 1.e9f;
        for (std::size_t i = 0; i < pts.size(); ++i) {
            const auto &a = pts[i], &b = pts[(i + 1) % pts.size()];
            area += static_cast<double>(a[0]) * b[1] - static_cast<double>(b[0]) * a[1];
            z = (std::min)(z, a[2]);
        }
        if (area < 0) std::reverse(pts.begin(), pts.end());
        mesh_geo_cap();
        const auto v0 = mesh_edit.verts.size(), f0 = mesh_edit.faces.size();
        std::vector<int> loop;
        for (const auto& p : pts) {
            MeshVert v{};
            v.x = p[0];
            v.y = p[1];
            v.z = z;
            loop.push_back(static_cast<int>(mesh_edit.verts.size()));
            mesh_edit.verts.push_back(v);
        }
        std::vector<std::array<int, 3>> tris;
        if (!mesh_fill_polygon(loop, tris) || tris.empty()) {
            mesh_cap_drop();
            panel.set_status(omsi::ui::i18n::tr_lit("Contorno: los lados se cruzan"));
            return;
        }
        for (auto t : tris) {
            const auto &a = mesh_edit.verts[static_cast<std::size_t>(t[0])], &b = mesh_edit.verts[static_cast<std::size_t>(t[1])],
                       &c = mesh_edit.verts[static_cast<std::size_t>(t[2])];
            if ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x) < 0.f) std::swap(t[1], t[2]);
            mesh_edit.faces.push_back(mesh_new_face(t[0], t[1], t[2], mesh_edit.tex_sel));
        }
        mesh_select_new(v0, f0);
        mesh_extrude_region();
        if (mesh_xform.active) {
            mesh_xform.local = false;
            mesh_xform.axis = 2;
            panel.set_status(omsi::ui::i18n::tr_lit("Altura de las paredes: mové el mouse o escribila (ej. 6) y Enter"));
        }
    };
    auto mesh_trace_click = [&](float mx, float my, float fw, float fh, const float* wvp) {
        std::array<float, 3> p{};
        int kind = 0;
        if (!mesh_trace_point(mx, my, fw, fh, wvp, p, kind)) return;
        editor_log::event("MESH_TRACE", "corner " + std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + " kind=" + std::to_string(kind));
        mesh_trace.num.clear();
        if (kind == 2) {
            mesh_trace_finish();
            return;
        }
        mesh_trace.pts.push_back(p);
    };
    mesh_undo_tool_fn = [&]() -> bool {
        if (mesh_edit.uv_g) {
            mesh_uv_g_end(true);
            return true;
        }
        if (mesh_xform.active) {
            mesh_xform_cancel();
            return true;
        }
        if (mesh_trace.on && !mesh_trace.pts.empty()) {
            mesh_trace.pts.pop_back();
            return true;
        }
        if (mesh_edit.knife_on && !mesh_edit.knife_pts.empty()) {
            mesh_edit.knife_pts.pop_back();
            if (!mesh_edit.knife_eye.empty()) mesh_edit.knife_eye.pop_back();
            return true;
        }
        return false;
    };
    auto mesh_trace_start = [&]() {
        mesh_loopcut_cancel();
        mesh_knife_cancel();
        mesh_edit.circle_sel = false;
        mesh_trace_cancel();
        mesh_trace.on = true;
        panel.set_status(omsi::ui::i18n::tr_lit("Contorno: clic en cada esquina, clic en la primera (o Enter) lo cierra"));
    };
    auto draw_mesh_trace = [&](float mx, float my, float fw, float fh, const float* wvp) {
        if (!mesh_trace.on) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const ImVec2 org = ImGui::GetMainViewport()->Pos;
        auto at = [&](const std::array<float, 3>& p, ImVec2& s) {
            float x = 0.f, y = 0.f;
            if (!world_to_screen(p[0], p[1], p[2] + 0.05f, 0, 0, fw, fh, wvp, x, y)) return false;
            s = ImVec2(org.x + x, org.y + y);
            return true;
        };
        const ImU32 col = IM_COL32(255, 196, 60, 255), dark = IM_COL32(0, 0, 0, 190), good = IM_COL32(90, 230, 140, 255);
        auto side = [&](const std::array<float, 3>& a, const std::array<float, 3>& b, ImU32 c) {
            ImVec2 sa, sb;
            if (!at(a, sa) || !at(b, sb)) return;
            dl->AddLine(sa, sb, dark, 5.f);
            dl->AddLine(sa, sb, c, 2.6f);
            char t[32];
            std::snprintf(t, sizeof(t), "%.2f m", static_cast<double>(std::hypot(b[0] - a[0], b[1] - a[1])));
            const ImVec2 m((sa.x + sb.x) * 0.5f + 8.f, (sa.y + sb.y) * 0.5f - 18.f), ts = ImGui::CalcTextSize(t);
            dl->AddRectFilled(ImVec2(m.x - 4.f, m.y - 2.f), ImVec2(m.x + ts.x + 4.f, m.y + ts.y + 2.f), dark, 4.f);
            dl->AddText(m, IM_COL32_WHITE, t);
        };
        const auto& q = mesh_trace.pts;
        for (std::size_t i = 1; i < q.size(); ++i) side(q[i - 1], q[i], col);
        std::array<float, 3> cur{};
        int kind = 0;
        if (!imgui_overlay.wants_capture_mouse() && mesh_trace_point(mx, my, fw, fh, wvp, cur, kind)) {
            if (!q.empty()) side(q.back(), cur, kind ? good : col);
            ImVec2 s;
            if (at(cur, s)) dl->AddCircle(s, kind == 1 || kind == 2 ? 10.f : 6.f, kind ? good : col, 20, 2.4f);
        }
        for (const auto& p : q) {
            ImVec2 s;
            if (!at(p, s)) continue;
            dl->AddCircleFilled(s, 6.5f, dark);
            dl->AddCircleFilled(s, 5.f, col);
        }
    };

    // Shift+A at the mouse
    auto draw_mesh_shape_menu = [&](float mx, float my, float fw, float fh) {
        if (shape_menu_req) {
            shape_menu_req = false;
            shape_menu_x = mx;
            shape_menu_y = my;
            ImGui::OpenPopup("###mesh_shapes");
        }
        if (!ImGui::BeginPopup("###mesh_shapes")) return;
        ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Agregar"));
        ImGui::Separator();
        if (ImGui::MenuItem(omsi::ui::i18n::tr_lit("Contorno sobre el terreno"), "P")) mesh_trace_start();
        ImGui::Separator();
        for (int k = 0; k < editor::kMeshShapes; ++k) {
            if (k == editor::kShapeGable) ImGui::Separator();
            if (!ImGui::MenuItem(shape_name(k))) continue;
            float x = 0.f, y = 0.f, z = 0.f;
            if (!mesh_ground_at(shape_menu_x, shape_menu_y, fw, fh, x, y, z)) mesh_shape_spot(x, y, z);
            mesh_add_shape(editor::mesh_shape_default(k), x, y, z, 0.f);
        }
        ImGui::EndPopup();
    };
    // the panel's block: a button per shape, and the measures of the last one added
    auto draw_mesh_shape_panel = [&](float width) {
        const int cols = width > 330.f ? 4 : 3;
        const float w = (width - ImGui::GetStyle().ItemSpacing.x * static_cast<float>(cols - 1)) / static_cast<float>(cols);
        int n = 0;
        for (const int k : {editor::kShapePlane, editor::kShapeCube, editor::kShapeCircle, editor::kShapeSphere, editor::kShapeCylinder,
                            editor::kShapeCone, editor::kShapeTorus, editor::kShapeArch, editor::kShapeRamp, editor::kShapeStairs}) {
            if (n++ % cols) ImGui::SameLine();
            if (!ImGui::Button(shape_name(k), ImVec2(w, 0.f))) continue;
            float x = 0.f, y = 0.f, z = 0.f;
            mesh_shape_spot(x, y, z);
            mesh_add_shape(editor::mesh_shape_default(k), x, y, z, 0.f);
        }
        const float w2 = (width - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        for (const int k : {editor::kShapeGable, editor::kShapeHip}) {
            if (k == editor::kShapeHip) ImGui::SameLine();
            if (!ImGui::Button(shape_name(k), ImVec2(w2, 0.f))) continue;
            // on top of the selected faces when there are any: a roof the size of the house under it
            float lo[3] = {1.e9f, 1.e9f, 1.e9f}, hi[3] = {-1.e9f, -1.e9f, -1.e9f};
            float ex = 1.f, ey = 0.f, el = 0.f;
            std::vector<const MeshVert*> on;
            for (const int fi : mesh_edit.sel_faces) {
                if (fi < 0 || static_cast<std::size_t>(fi) >= mesh_edit.faces.size()) continue;
                const auto& f = mesh_edit.faces[static_cast<std::size_t>(fi)];
                const MeshVert* v[3] = {&mesh_edit.verts[static_cast<std::size_t>(f.i0)], &mesh_edit.verts[static_cast<std::size_t>(f.i1)],
                                        &mesh_edit.verts[static_cast<std::size_t>(f.i2)]};
                for (int i = 0; i < 3; ++i) on.push_back(v[i]);
            }
            auto o = editor::mesh_shape_default(k);
            float x = 0.f, y = 0.f, z = 0.f, yaw = 0.f;
            if (on.empty()) {
                mesh_shape_spot(x, y, z);
            } else {
                // the direction of its walls: the box around the faces is the smallest one
                float best = 1.e30f;
                for (std::size_t i = 0; i + 2 < on.size(); i += 3)
                    for (int e = 0; e < 3; ++e) {
                        const auto *a = on[i + static_cast<std::size_t>(e)], *b = on[i + static_cast<std::size_t>((e + 1) % 3)];
                        const float dx = b->x - a->x, dy = b->y - a->y, l = std::hypot(dx, dy);
                        if (l < 0.05f) continue;
                        const float ux = dx / l, uy = dy / l;
                        float u0 = 1.e30f, u1 = -1.e30f, v0 = 1.e30f, v1 = -1.e30f;
                        for (const auto* p : on) {
                            const float u = p->x * ux + p->y * uy, v = -p->x * uy + p->y * ux;
                            u0 = (std::min)(u0, u), u1 = (std::max)(u1, u), v0 = (std::min)(v0, v), v1 = (std::max)(v1, v);
                        }
                        if ((u1 - u0) * (v1 - v0) >= best) continue;
                        best = (u1 - u0) * (v1 - v0);
                        ex = ux, ey = uy, el = l;
                        lo[0] = u0, hi[0] = u1, lo[1] = v0, hi[1] = v1;
                    }
                for (const auto* p : on) hi[2] = (std::max)(hi[2], p->z);
                (void)el;
                const float eave = 0.35f, cu = (lo[0] + hi[0]) * 0.5f, cv = (lo[1] + hi[1]) * 0.5f;
                x = cu * ex - cv * ey;
                y = cu * ey + cv * ex;
                z = hi[2];
                yaw = std::atan2(ey, ex);
                o.size[0] = hi[0] - lo[0] + 2 * eave;
                o.size[1] = hi[1] - lo[1] + 2 * eave;
                o.size[2] = (std::min)(o.size[0], o.size[1]) * 0.32f;
            }
            mesh_add_shape(o, x, y, z, yaw);
        }
        if (!mesh_shape_editable()) return;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.14f, 0.24f, 0.18f, 0.55f));
        if (ImGui::BeginChild("##shape_last", ImVec2(0.f, 0.f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding)) {
            ImGui::TextUnformatted(shape_name(shape_last.opt.kind));
            auto& o = shape_last.opt;
            bool ch = false;
            const bool flat = o.kind == editor::kShapePlane || o.kind == editor::kShapeCircle;
            ImGui::SetNextItemWidth(-1.f);
            ch |= flat ? ImGui::DragFloat2("##size", o.size, 0.05f, 0.01f, 500.f, "%.2f m") : ImGui::DragFloat3("##size", o.size, 0.05f, 0.01f, 500.f, "%.2f m");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Ancho, largo y alto (doble clic para escribir)"));
            float deg = shape_last.yaw * 57.29578f;
            ImGui::SetNextItemWidth(w2 - 8.f);
            if (ImGui::DragFloat("##yaw", &deg, 0.5f, -360.f, 360.f, "%.1f°")) shape_last.yaw = deg / 57.29578f, ch = true;
            const bool round = o.kind == editor::kShapeCircle || o.kind == editor::kShapeSphere || o.kind == editor::kShapeCylinder ||
                               o.kind == editor::kShapeCone || o.kind == editor::kShapeTorus || o.kind == editor::kShapeStairs || o.kind == editor::kShapeArch;
            if (round) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(-1.f);
                ch |= ImGui::SliderInt("##seg", &o.seg, 3, 64, o.kind == editor::kShapeStairs ? omsi::ui::i18n::tr_lit("%d escalones") : omsi::ui::i18n::tr_lit("%d lados"));
            }
            if (ch) mesh_shape_redo();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    };
