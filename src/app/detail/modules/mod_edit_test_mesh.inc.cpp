    // Test of the mesh editor and of the .sco path editor (off unless FEDITOR_EDIT_TEST=mesh): every operation with undo and
    // redo ten times over, a long random run, everything undone / redone and more, half undone and something new, Ctrl+Z in
    // the middle of a move, many vertices at once, saving and reading back.
    //  FEDITOR_EDIT_SEED=<n>     the random part
    //  FEDITOR_EDIT_DIR=<dir>    where the test's object is saved (its own folder, removed afterwards by whoever runs this)
    //  FEDITOR_EDIT_SCO=<file>   a .sco of the test with paths and traffic lights; without it the path editor is not tested
    //  FEDITOR_EDIT_FIELD=x,y    the panel's X field of the path editor on the screen, dragged (without it: SKIP)
    //  FEDITOR_EDIT_ACTS=<file>  more of them, from the panels: "mesh|name|order;order" or "path|name|order;order", the
    //                            orders those of OMSI_UI_SCRIPT; a name that begins with "=" must change nothing
    // Operations are the ones the keys, clicks and buttons call; the path editor gets real keys. The log has
    // "edit_test mesh <action> OK|FAIL: <what>" and at the end "edit_test mesh DONE ok=N fail=M"; then the editor closes.
    struct EditTestMesh {
        struct Print {
            MeshSnap m;
            bool dirty = false;
            std::vector<std::string> drawn;
        };
        struct Act {
            std::string name;
            std::function<void()> go;
            bool nothing = false; // it must leave all as it was, and no step
            bool swaps = false;   // it changes what the last step did: the count of steps stays
        };
        struct UiAct { // with the keys and the mouse only
            std::string name;
            std::vector<std::string> prep; // before it is looked at
            std::function<std::vector<std::string>()> keys;
            bool nothing = false, must = true;
            std::size_t steps = 0; // so many exactly (0: any)
        };
        struct PathPrint {
            bool active = false, has_tl = false;
            int sel = -1;
            std::vector<sco::ScoPath> paths;
            sco::ScoTrafficLightsGroup tl;
            std::vector<std::string> drawn;
        };
        struct PathAct {
            std::string name;
            std::vector<std::string> keys;
            std::function<void()> go;
            bool nothing = false;
            bool must = true; // it has to change something
        };
        int phase = 0, frame = 0, wait = 0, ok = 0, bad = 0, i = 0, sub = 0, rep = 0;
        std::size_t steps = 0;
        std::vector<Act> acts;
        std::vector<UiAct> uacts;
        std::vector<std::string> now; // the orders of the one going on
        std::size_t n1 = 0;
        std::vector<PathAct> pacts;
        std::vector<std::pair<std::size_t, Print>> trail; // the history's length after each action, the mesh then
        std::vector<PathPrint> ptrail;
        PathPrint pa, pb;
        std::mt19937 rnd;
        float x = 0.f, y = 0.f, z = 0.f;
        std::int32_t oid = 0;
        std::string file0;
        std::filesystem::path dir, sco;
        double slowest = 0.0;
        std::size_t bytes = 0;
    } emt;
    const auto emt_say = [&](const std::string& what, const std::string& why) {
        (why.empty() ? emt.ok : emt.bad) += 1;
        if (why.empty()) log::info("edit_test mesh " + what + " OK");
        else log::warn("edit_test mesh " + what + " FAIL: " + why);
    };
    // a chunk as the renderer has it, without its number (a line made again gets another one); "" when it is not shown
    const auto emt_chunk = [&](std::size_t c) -> std::string {
        if (c == static_cast<std::size_t>(-1)) return {};
        const auto s = renderer.chunk_debug_line(c);
        if (s.find(" vis=1") == std::string::npos) return {};
        const auto a = s.find(" idx="), b = s.find(" opacity="), d = s.find(" bbox=");
        if (a == std::string::npos || b == std::string::npos || d == std::string::npos) return s;
        return s.substr(a, b - a) + s.substr(d);
    };
    const auto emt_print = [&]() {
        EditTestMesh::Print p;
        p.m = mesh_capture_snap();
        p.dirty = mesh_edit.dirty;
        // (without a texture it is white, by a texture of its own or by none: the same picture)
        const auto plain = [](std::string s) {
            if (const auto a = s.find(" tex="), b = s.find(" bbox="); a < b && b != std::string::npos) s.erase(a, b - a);
            return s;
        };
        // (by the texture's name: the list of them grows, and with it the place of the mesh without one)
        for (std::size_t i = 0; i < mesh_edit.preview_chunks.size(); ++i) {
            const auto s = emt_chunk(mesh_edit.preview_chunks[i]);
            if (s.empty()) continue;
            p.drawn.push_back(i < mesh_edit.tex_list.size() ? omsi::path_utf8(mesh_edit.tex_list[i].filename()) + s : "no texture" + plain(s));
        }
        p.drawn.push_back("edges" + plain(emt_chunk(mesh_edit.edge_overlay_chunk)));
        return p;
    };
    // the first thing that differs, "" when none does
    const auto emt_diff = [](const EditTestMesh::Print& a, const EditTestMesh::Print& b) -> std::string {
        const auto num = [](const char* what, std::size_t x, std::size_t y) { return std::string(what) + " " + std::to_string(x) + " -> " + std::to_string(y); };
        const auto &m = a.m, &n = b.m;
        if (m.verts.size() != n.verts.size()) return num("vertices", m.verts.size(), n.verts.size());
        if (m.edges.size() != n.edges.size()) return num("edges", m.edges.size(), n.edges.size());
        if (m.faces.size() != n.faces.size()) return num("faces", m.faces.size(), n.faces.size());
        for (std::size_t i = 0; i < m.verts.size(); ++i) {
            const auto &p = m.verts[i], &q = n.verts[i];
            if (p.x != q.x || p.y != q.y || p.z != q.z) return "vertex " + std::to_string(i) + " is elsewhere";
            if (p.src_kind != q.src_kind || p.src_id != q.src_id) return "vertex " + std::to_string(i) + " source";
        }
        for (std::size_t i = 0; i < m.edges.size(); ++i)
            if (m.edges[i].a != n.edges[i].a || m.edges[i].b != n.edges[i].b) return "edge " + std::to_string(i) + " ends";
        for (std::size_t i = 0; i < m.faces.size(); ++i) {
            const auto &p = m.faces[i], &q = n.faces[i];
            if (p.i0 != q.i0 || p.i1 != q.i1 || p.i2 != q.i2) return "face " + std::to_string(i) + " corners";
            if (p.mat != q.mat || p.slot != q.slot) return "face " + std::to_string(i) + " material";
            if (p.u0 != q.u0 || p.v0 != q.v0 || p.u1 != q.u1 || p.v1 != q.v1 || p.u2 != q.u2 || p.v2 != q.v2) return "face " + std::to_string(i) + " uv";
        }
        if (m.slots.size() != n.slots.size()) return num("slots", m.slots.size(), n.slots.size());
        for (std::size_t i = 0; i < m.slots.size(); ++i) {
            const auto &p = m.slots[i], &q = n.slots[i];
            if (p.name != q.name || p.tex != q.tex || p.alpha != q.alpha || p.fixed.power != q.fixed.power || p.fixed.diffuse[0] != q.fixed.diffuse[0])
                return "slot " + std::to_string(i) + " material";
        }
        if (m.sel_verts != n.sel_verts) return num("picked vertices", m.sel_verts.size(), n.sel_verts.size());
        if (m.sel_edges != n.sel_edges) return num("picked edges", m.sel_edges.size(), n.sel_edges.size());
        if (m.sel_faces != n.sel_faces) return num("picked faces", m.sel_faces.size(), n.sel_faces.size());
        if (m.sel_uv != n.sel_uv) return num("picked uv", m.sel_uv.size(), n.sel_uv.size());
        if (m.src_sel.size() != n.src_sel.size()) return num("picked on the source", m.src_sel.size(), n.src_sel.size());
        if (m.active_slot != n.active_slot) return num("active slot", static_cast<std::size_t>(m.active_slot + 1), static_cast<std::size_t>(n.active_slot + 1));
        if (a.dirty != b.dirty) return a.dirty ? "changed -> not changed" : "not changed -> changed";
        if (a.drawn.size() != b.drawn.size()) return num("DRAWN: meshes", a.drawn.size(), b.drawn.size());
        // (the select mode is no change of the mesh and no step; the last one is the lines, which show it)
        for (std::size_t i = 0; i + (m.pick != n.pick ? 1u : 0u) < a.drawn.size(); ++i)
            if (a.drawn[i] != b.drawn[i]) return "DRAWN: mesh " + std::to_string(i) + ":" + a.drawn[i] + " ->" + b.drawn[i];
        return {};
    };
    const auto emt_view = [&](float& mx, float& my, float& fw, float& fh, float wvp[16]) {
        input::cursor_to_framebuffer(window, mx, my, fw, fh);
        camera.build_world_view_proj(fw / (std::max)(1.f, fh), wvp);
    };
    // what an amount typed during a G / R / S does; `end`: 1 Enter, 0 Esc, -1 left going
    const auto emt_drag = [&](const std::string& typed, int axis, int end, float pull = 0.f) {
        if (!mesh_xform.active) return;
        float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{};
        emt_view(mx, my, fw, fh, wvp);
        mesh_xform.num = typed;
        if (axis >= 0) mesh_xform.axis = axis;
        mesh_xform_tick(mesh_xform.start_mx + pull, mesh_xform.start_my, fw, fh, wvp);
        if (end == 1) mesh_xform_confirm();
        else if (end == 0) mesh_xform_cancel();
    };
    const auto emt_faces = [&](int n) { // the first n faces (or a random few), as clicks with Shift pick them
        mesh_deselect_all();
        mesh_edit.pick = MeshEdit::Pick::Faces;
        const int total = static_cast<int>(mesh_edit.faces.size());
        for (int k = 0; k < n && total > 0; ++k)
            mesh_click_id(mesh_edit.sel_faces, n >= 100 ? k % total : static_cast<int>(emt.rnd() % static_cast<unsigned>(total)), mesh_edit.last_face, true, k == 0);
        mesh_uv_sync_from_3d();
    };
    const auto emt_shape = [&](int kind, float dx, int seg = 0) {
        auto o = editor::mesh_shape_default(kind);
        if (seg) o.seg = seg;
        mesh_add_shape(o, emt.x + dx, emt.y, emt.z, 0.3f);
    };
    const auto emt_click = [&](bool shift, bool ctrl) { // a click on the middle of a face, edge or vertex of the mesh
        if (mesh_edit.faces.empty()) return;
        float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{};
        emt_view(mx, my, fw, fh, wvp);
        const auto& f = mesh_edit.faces[emt.rnd() % mesh_edit.faces.size()];
        const auto &a = mesh_edit.verts[static_cast<std::size_t>(f.i0)], &b = mesh_edit.verts[static_cast<std::size_t>(f.i1)],
                   &c = mesh_edit.verts[static_cast<std::size_t>(f.i2)];
        if (world_to_screen((a.x + b.x + c.x) / 3.f, (a.y + b.y + c.y) / 3.f, (a.z + b.z + c.z) / 3.f, 0, 0, fw, fh, wvp, mx, my))
            handle_mesh_click(mx, my, fw, fh, wvp, shift, ctrl);
    };
    const auto emt_make_acts = [&]() {
        auto& A = emt.acts;
        A.clear();
        const auto add = [&](const std::string& n, std::function<void()> f, bool nothing = false) { A.push_back({n, std::move(f), nothing}); };
        for (int k = 0; k < editor::kMeshShapes; ++k) add("shape_" + std::to_string(k), [&, k] { emt_shape(k, static_cast<float>(k) * 4.f); });
        add("shape_measures", [&] {
            if (!mesh_shape_editable()) return;
            shape_last.opt.size[0] += 1.f;
            mesh_shape_redo();
        });
        A.back().swaps = true;
        add("select_all", [&] { mesh_toggle_select_all(); });
        add("pick_3_faces", [&] { emt_faces(3); });
        add("select_more", [&] { mesh_select_more(); });
        add("select_less", [&] { mesh_select_less(); });
        add("select_linked", [&] { mesh_select_linked(); });
        for (const auto pk : {MeshEdit::Pick::Verts, MeshEdit::Pick::Edges, MeshEdit::Pick::Faces})
            for (int k = 0; k < 3; ++k)
                add("click_" + std::to_string(static_cast<int>(pk)) + (k == 1 ? "_shift" : k == 2 ? "_ctrl" : ""), [&, pk, k] {
                    mesh_edit.pick = pk;
                    emt_click(k == 1, k == 2);
                });
        add("pick_faces", [&] { emt_faces(4); });
        add("move", [&] { mesh_xform_begin(0), emt_drag("1.5", 0, 1); });
        add("move_uv_fixed", [&] {
            mesh_xform_begin(0);
            mesh_xform.uv_lock = mesh_xform.skip_weld = true; // (G again)
            emt_drag("0.7", 1, 1);
        });
        add("rotate", [&] { mesh_xform_begin(1), emt_drag("30", 2, 1); });
        add("scale", [&] { mesh_xform_begin(2), emt_drag("1.4", -1, 1); });
        add("move_esc", [&] { mesh_xform_begin(0), emt_drag("2", 1, 0); }, true);
        add("move_ctrl_z", [&] { mesh_xform_begin(0), emt_drag("2", 1, -1), mesh_undo_face(); }, true);
        add("move_nothing", [&] { mesh_xform_begin(0), emt_drag("0", 0, 1); }, true);
        add("extrude", [&] { mesh_extrude_region(), emt_drag("1", 2, 1); });
        add("extrude_esc", [&] { mesh_extrude_region(), emt_drag("1", 2, 0); }, true);
        add("inset", [&] { mesh_inset(), emt_drag("0.2", -1, 1, 40.f); });
        add("inset_esc", [&] { mesh_inset(), emt_drag("0.2", -1, 0, 40.f); }, true);
        add("duplicate", [&] { mesh_duplicate(false), emt_drag("1", 1, 1); });
        add("duplicate_linked", [&] { mesh_duplicate(true), emt_drag("0.5", 0, 1); });
        add("split", [&] { mesh_split_sel(), emt_drag("0.5", 1, 1); });
        add("pick_2_faces", [&] { emt_faces(2); });
        add("subdivide", [&] { mesh_edit.pick = MeshEdit::Pick::Faces, mesh_subdivide_sel(); });
        add("beautify", [&] { mesh_fill_alt(); });
        add("flip", [&] { mesh_flip_faces(); });
        add("normals_out", [&] { mesh_recalc_n(); });
        add("uv_cube", [&] { mesh_cube_uv_sel(); });
        add("uv_right", [&] { mesh_uv_nudge(0.05f, 0.f), mesh_refresh_preview(); });
        add("uv_centre", [&] { mesh_uv_nudge(0.31f, 0.f), mesh_uv_center(), mesh_refresh_preview(); });
        add("uv_bigger", [&] { mesh_uv_zoom(1.1f), mesh_refresh_preview(); });
        add("uv_mirror", [&] { mesh_uv_flip(true, false), mesh_refresh_preview(); });
        const auto uv_drag = [&](bool cancel, bool undo) {
            mesh_uv_g_begin(0);
            if (!mesh_edit.uv_g) return;
            mesh_edit.uv_g_mx -= 60.f; // (the pointer has gone 60 px since)
            mesh_uv_g_apply(0.f, 0.f, 512.f);
            if (undo) mesh_undo_face();
            else mesh_uv_g_end(cancel);
        };
        add("uv_move", [uv_drag] { uv_drag(false, false); });
        add("uv_move_esc", [uv_drag] { uv_drag(true, false); }, true);
        add("uv_move_ctrl_z", [uv_drag] { uv_drag(false, true); }, true);
        add("slot_new", [&] { mesh_slot_add(); });
        add("slot_assign", [&] { mesh_slot_assign_sel(mesh_edit.active_slot); });
        add("slot_texture", [&] {
            if (mesh_edit.tex_list.empty()) return;
            mesh_slot_set_tex(mesh_edit.active_slot, static_cast<int>(emt.rnd() % mesh_edit.tex_list.size()));
        });
        add("texture_on_faces", [&] {
            if (!mesh_edit.tex_list.empty()) mesh_assign_sel_mat(static_cast<int>(emt.rnd() % mesh_edit.tex_list.size()));
        });
        add("texture_taken", [&] {
            if (!mesh_edit.tex_list.empty()) mesh_take_texture(mesh_edit.tex_list[emt.rnd() % mesh_edit.tex_list.size()]);
        });
        add("slot_select", [&] { mesh_slot_select(mesh_edit.active_slot, false); });
        add("slot_deselect", [&] { mesh_slot_deselect(mesh_edit.active_slot); });
        add("slot_delete", [&] { mesh_slot_delete(mesh_edit.active_slot); });
        add("outline", [&] {
            mesh_trace_start();
            for (const auto& [dx, dy] : {std::pair{0.f, 0.f}, std::pair{6.f, 0.f}, std::pair{6.f, 4.f}, std::pair{0.f, 4.f}})
                mesh_trace.pts.push_back({emt.x + dx, emt.y - 12.f + dy, emt.z}); // (as clicks on the ground there leave them)
            mesh_trace_finish();
            emt_drag("3", 2, 1);
        });
        add("outline_crossed", [&] {
            mesh_trace_start();
            for (const auto& [dx, dy] : {std::pair{0.f, 0.f}, std::pair{6.f, 0.f}, std::pair{0.f, 0.f}}) mesh_trace.pts.push_back({emt.x + dx, emt.y - 20.f + dy, emt.z});
            mesh_trace_finish();
        }, true);
        add("delete_during_move", [&] { // (it wrote past the end of the vertices)
            emt_faces(3);
            mesh_xform_begin(0), emt_drag("1", 0, -1);
            mesh_delete_sel();
            float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{};
            emt_view(mx, my, fw, fh, wvp);
            mesh_xform_tick(mx, my, fw, fh, wvp);
        });
        add("pick_again", [&] { emt_faces(2); });
        add("delete", [&] { mesh_delete_sel(); });
    };
    // does it, then back and forth ten times
    const auto emt_run = [&](const EditTestMesh::Act& a) {
        auto p0 = emt_print();
        auto n0 = mesh_edit.undo.size();
        const auto r0 = mesh_edit.redo.size();
        const auto t0 = std::chrono::steady_clock::now();
        a.go();
        emt.slowest = (std::max)(emt.slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        if (mesh_xform.active || mesh_edit.uv_g) return emt_say(a.name, "a move is still going");
        const auto p1 = emt_print();
        const auto n1 = mesh_edit.undo.size();
        if (a.nothing) {
            if (const auto d = emt_diff(p0, p1); !d.empty()) return emt_say(a.name, "was to change nothing: " + d);
            if (n1 != n0) return emt_say(a.name, "left " + std::to_string(n1) + " steps, there were " + std::to_string(n0));
            return emt_say(a.name, mesh_edit.redo.size() != r0 ? "the steps to redo were lost" : "");
        }
        const auto d01 = emt_diff(p0, p1);
        if (a.swaps && n1 == n0 && n0 > 0) { // (back is to before the step it changed)
            mesh_undo_face();
            p0 = emt_print();
            mesh_redo_face();
            --n0;
        }
        if (n1 == n0) return emt_say(a.name, d01.empty() ? "" : "changed without a step to undo: " + d01);
        for (int rep = 0; rep < 10; ++rep) {
            for (auto k = n0; k < n1; ++k) mesh_undo_face();
            if (const auto d = emt_diff(p0, emt_print()); !d.empty()) return emt_say(a.name, "undo " + std::to_string(rep) + ": " + d);
            for (auto k = n0; k < n1; ++k) mesh_redo_face();
            if (const auto d = emt_diff(p1, emt_print()); !d.empty()) return emt_say(a.name, "redo " + std::to_string(rep) + ": " + d);
        }
        emt_say(a.name + (d01.empty() ? " (changed nothing)" : ""), "");
    };
    const auto emt_path_print = [&]() {
        EditTestMesh::PathPrint p;
        p.active = sco_path_edit.active;
        if (p.active) {
            p.has_tl = sco_path_edit.has_tl;
            p.sel = sco_path_edit.sel;
            p.paths = sco_path_edit.paths;
            p.tl = sco_path_edit.tl;
        }
        for (const auto& r : path_rails)
            if (r.alive && r.from_object && r.owner_id == emt.oid) p.drawn.push_back(std::to_string(r.path_index) + emt_chunk(r.chunk));
        std::sort(p.drawn.begin(), p.drawn.end());
        return p;
    };
    const auto emt_path_diff = [](const EditTestMesh::PathPrint& a, const EditTestMesh::PathPrint& b) -> std::string {
        if (a.active != b.active) return b.active ? "the path editor opened" : "the path editor closed";
        if (a.paths.size() != b.paths.size()) return "paths " + std::to_string(a.paths.size()) + " -> " + std::to_string(b.paths.size());
        for (std::size_t i = 0; i < a.paths.size(); ++i) {
            if (a.paths[i] == b.paths[i]) continue;
            const auto &p = a.paths[i], &q = b.paths[i];
            char t[240];
            std::snprintf(t, sizeof(t), "path %zu: %.3f %.3f %.3f h%.2f r%.2f l%.2f -> %.3f %.3f %.3f h%.2f r%.2f l%.2f", i, static_cast<double>(p.x), static_cast<double>(p.y),
                          static_cast<double>(p.z), static_cast<double>(p.heading_deg), static_cast<double>(p.radius), static_cast<double>(p.length), static_cast<double>(q.x),
                          static_cast<double>(q.y), static_cast<double>(q.z), static_cast<double>(q.heading_deg), static_cast<double>(q.radius), static_cast<double>(q.length));
            return t;
        }
        if (a.has_tl != b.has_tl || !(a.tl == b.tl)) return "traffic lights";
        if (a.sel != b.sel) return "picked path " + std::to_string(a.sel) + " -> " + std::to_string(b.sel);
        if (a.drawn.size() != b.drawn.size()) return "DRAWN: lines " + std::to_string(a.drawn.size()) + " -> " + std::to_string(b.drawn.size());
        for (std::size_t i = 0; i < a.drawn.size(); ++i)
            if (a.drawn[i] != b.drawn[i]) return "DRAWN: line " + a.drawn[i] + " -> " + b.drawn[i];
        return {};
    };
    // a place of the window (0..1), as an order wants it
    const auto emt_at = [](float x, float y) {
        char b[48];
        std::snprintf(b, sizeof(b), "%.0f %.0f", static_cast<double>(ImGui::GetIO().DisplaySize.x * x), static_cast<double>(ImGui::GetIO().DisplaySize.y * y));
        return std::string(b);
    };
    const auto emt_file_acts = [](const std::string& kind) {
        std::vector<std::pair<std::string, std::vector<std::string>>> out;
        const char* e = std::getenv("FEDITOR_EDIT_ACTS");
        std::ifstream f(std::filesystem::u8path(e ? e : ""));
        for (std::string s; std::getline(f, s);) {
            while (!s.empty() && s.back() == '\r') s.pop_back();
            const auto a = s.find('|'), b = a == std::string::npos ? a : s.find('|', a + 1);
            if (b == std::string::npos || b == a + 1 || s.substr(0, a) != kind) continue;
            std::vector<std::string> l;
            std::istringstream in(s.substr(b + 1));
            for (std::string k; std::getline(in, k, ';');) l.push_back(k);
            out.emplace_back(s.substr(a + 1, b - a - 1), std::move(l));
        }
        return out;
    };
    // where a point of the world is, in the window; "" when the 3D view does not show it
    const auto emt_spot = [&](float x, float y, float z) -> std::string {
        float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{}, sx = 0.f, sy = 0.f;
        emt_view(mx, my, fw, fh, wvp);
        if (!world_to_screen(x, y, z, 0, 0, fw, fh, wvp, sx, sy)) return {};
        sx /= (std::max)(1.f, fw), sy /= (std::max)(1.f, fh);
        if (sx < 0.26f || sx > 0.8f || sy < 0.1f || sy > 0.68f) return {}; // (the panels)
        return emt_at(sx, sy);
    };
    // the middle of the k-th face that can be seen (from the last one made)
    const auto emt_seen = [&](int k) -> std::string {
        std::array<float, 3> e{};
        camera.eye_position(e[0], e[1], e[2]);
        for (int i = static_cast<int>(mesh_edit.faces.size()); i-- > 0;) {
            const auto& f = mesh_edit.faces[static_cast<std::size_t>(i)];
            const auto &a = mesh_edit.verts[static_cast<std::size_t>(f.i0)], &b = mesh_edit.verts[static_cast<std::size_t>(f.i1)],
                       &c = mesh_edit.verts[static_cast<std::size_t>(f.i2)];
            const float x = (a.x + b.x + c.x) / 3.f, y = (a.y + b.y + c.y) / 3.f, z = (a.z + b.z + c.z) / 3.f;
            const float dx = x - e[0], dy = y - e[1], dz = z - e[2], d = std::sqrt(dx * dx + dy * dy + dz * dz);
            float at = 0.f;
            if (d < 1e-3f || mesh_ray_face_any(e[0], e[1], e[2], dx / d, dy / d, dz / d, at) != i) continue;
            const auto s = emt_spot(x, y, z);
            if (!s.empty() && k-- == 0) return s;
        }
        return emt_at(0.5f, 0.45f);
    };
    // the mesh editor with nothing but its keys and the mouse
    const auto emt_make_ui_acts = [&]() {
        auto& A = emt.uacts;
        A.clear();
        using L = std::vector<std::string>;
        const std::string a = emt_at(0.5f, 0.45f), b = emt_at(0.56f, 0.38f);
        const auto fixed = [](L l) { return [l] { return l; }; };
        const auto drag = [&](const std::string& key) { return fixed({"move " + a, key, "move " + b, "wait 0.1", "click " + b}); };
        const auto face = [&](const std::string& before, int k, const std::string& after) {
            return [&, before, k, after] {
                L l;
                if (!before.empty()) l.push_back(before);
                l.push_back("click " + emt_seen(k));
                if (!after.empty()) l.push_back(after);
                return l;
            };
        };
        A.push_back({"ui_shift_a_cube", {}, [&, a] {
                         // the sixth line of the menu that opens at the mouse
                         const auto& st = ImGui::GetStyle();
                         const float fs = ImGui::GetFontSize(), y = st.WindowPadding.y + 4.f * (fs + st.ItemSpacing.y) - fs * 0.5f + 2.f * (1.f + st.ItemSpacing.y) - st.ItemSpacing.y;
                         float px = 0.f, py = 0.f;
                         (void)std::sscanf(a.c_str(), "%f %f", &px, &py);
                         char t[64];
                         std::snprintf(t, sizeof(t), "click %.0f %.0f", static_cast<double>(px + 40.f), static_cast<double>(py + y));
                         return L{"move " + a, "vk shift+A", "wait 0.3", "shot mesh_menu", t, "wait 0.2"};
                     }});
        A.push_back({"ui_scale_typed", {}, fixed({"vk S", "vk 3", "vk enter"}), false, true, 1});
        A.push_back({"ui_click_face", {"vk 3"}, face("", 0, ""), false, true, 1});
        A.push_back({"ui_shift_click_face", {}, face("vkdown shift", 2, "vkup shift"), false, true, 1});
        A.push_back({"ui_move", {}, drag("vk G"), false, true, 1});
        A.push_back({"ui_move_esc", {}, fixed({"move " + a, "vk G", "move " + b, "vk esc"}), true});
        A.push_back({"ui_move_ctrl_z", {}, fixed({"move " + a, "vk G", "move " + b, "vk ctrl+Z"}), true});
        A.push_back({"ui_rotate", {}, drag("vk R"), false, true, 1});
        A.push_back({"ui_scale", {}, drag("vk S"), false, true, 1});
        A.push_back({"ui_extrude", {}, drag("vk E"), false, true, 1});
        A.push_back({"ui_extrude_esc", {}, fixed({"move " + a, "vk E", "move " + b, "vk esc"}), true});
        A.push_back({"ui_inset", {}, fixed({"vk I", "vk .", "vk 2", "vk enter"}), false, true, 1});
        A.push_back({"ui_inset_esc", {}, fixed({"move " + b, "vk I", "move " + a, "vk esc"}), true});
        A.push_back({"ui_duplicate", {}, fixed({"vk shift+D"}), false, true, 1}); // (the copy lies on the first one, chosen: G moves it)
        A.push_back({"ui_split", {}, drag("vk Y"), false, true});
        A.push_back({"ui_loop_cut", {}, [&] {
                         const auto p = emt_seen(1);
                         return L{"move " + p, "vk ctrl+R", "wait 0.2", "click " + p};
                     },
                     false, true, 1});
        A.push_back({"ui_loop_cut_off", {}, [&] { return L{"move " + emt_seen(1), "vk ctrl+R", "wait 0.2", "vk ctrl+R"}; }, true});
        A.push_back({"ui_knife", {}, [&] { return L{"vk K", "click " + emt_seen(0), "click " + emt_seen(1), "wait 0.1", "vk enter"}; }, false, true, 1});
        A.push_back({"ui_knife_ctrl_z", {}, [&] { return L{"vk K", "click " + emt_seen(0), "click " + emt_seen(1), "vk ctrl+Z", "vk ctrl+Z", "vk K"}; }, true});
        A.push_back({"ui_click_vertex", {"vk 1"}, [&] {
                         for (const auto& v : mesh_edit.verts)
                             if (const auto s = emt_spot(v.x, v.y, v.z); !s.empty()) return L{"click " + s};
                         return L{};
                     }, false, false});
        A.push_back({"ui_circle", {"vk 1"}, fixed({"vk C", "down " + a, "move " + b, "move " + a, "up " + a, "vk C"}), false, true, 1});
        A.push_back({"ui_move_x_typed", {}, fixed({"vk G", "vk X", "vk 1", "vk enter"}), false, true, 1});
        A.push_back({"ui_outline", {}, [&] {
                         const auto p = [&](float x, float y) { return "click " + emt_at(x, y); };
                         return L{"vk P", p(0.36f, 0.6f), p(0.42f, 0.6f), p(0.42f, 0.5f), p(0.36f, 0.5f), "vk enter", "wait 0.1", "vk 3", "vk enter"};
                     }});
        A.push_back({"ui_outline_ctrl_z", {}, [&] {
                         const auto p = [&](float x, float y) { return "click " + emt_at(x, y); };
                         return L{"vk P", p(0.36f, 0.6f), p(0.42f, 0.6f), "vk ctrl+Z", "vk ctrl+Z", "vk P"};
                     }, true});
        A.push_back({"ui_invert", {"vk 3"}, fixed({"vk ctrl+I"}), false, true, 1});
        A.push_back({"ui_linked", {}, fixed({"vk L"}), false, false});
        A.push_back({"ui_all", {}, fixed({"vk A"}), false, true, 1});
        for (auto& [name, l] : emt_file_acts("mesh")) A.push_back({(name[0] == '=' ? name.substr(1) : name), {"vk 3"}, fixed(l), name[0] == '='});
        A.push_back({"ui_pick_to_delete", {"vk 3"}, face("", 0, ""), false, false});
        A.push_back({"ui_delete", {}, fixed({"vk del"}), false, true, 1});
    };
    const auto emt_make_path_acts = [&]() {
        auto& A = emt.pacts;
        A.clear();
        // two places of the ground in the middle of the 3D view
        const auto m1 = "move " + emt_at(0.52f, 0.55f), m2 = "move " + emt_at(0.42f, 0.3f), c1 = "click " + emt_at(0.52f, 0.55f), c2 = "click " + emt_at(0.42f, 0.3f);
        const auto pick = [&](int k) { return [&, k] { sco_path_edit.select_only(k < static_cast<int>(sco_path_edit.paths.size()) ? k : 0); }; };
        A.push_back({"path_new_chained", {"vk N"}, pick(0)});
        A.push_back({"path_new", {m1, "vk N", m2, m1, c1}, pick(-1), false, false});
        A.push_back({"path_move", {m1, "vk G", m2, c2}, pick(0)});
        A.push_back({"path_move_esc", {m1, "vk G", m2, "vk esc"}, pick(1), true});
        A.push_back({"path_turn", {m1, "vk R", "move " + emt_at(0.6f, 0.4f), "click " + emt_at(0.6f, 0.4f)}, pick(0)}); // (not where it begins: path_move left it at m2)
        A.push_back({"path_turn_esc", {m1, "vk R", m2, "vk esc"}, pick(1), true});
        A.push_back({"path_clone", {m1, "vk D", m2, c2}, pick(0)});
        A.push_back({"path_clone_esc", {m1, "vk D", m2, "vk esc"}, pick(0), true});
        A.push_back({"path_copy_paste", {m2, "vk ctrl+C", "vk ctrl+V", m1, c1}, pick(1)});
        A.push_back({"path_paste_esc", {m2, "vk ctrl+C", "vk ctrl+V", m1, "vk esc"}, pick(1), true});
        A.push_back({"path_delete_key", {m1, "vk del"}, pick(1)});
        A.push_back({"path_delete_2", {}, [&] {
                         sco_path_edit.select_only(0);
                         sco_path_edit.toggle_select(1);
                         sco_path_edit.req_delete = true;
                     }});
        const char* const field = std::getenv("FEDITOR_EDIT_FIELD");
        float px = 0.f, py = 0.f;
        if (field && std::sscanf(field, "%f,%f", &px, &py) == 2) {
            const auto p = [&](const char* op, float dx) {
                char t[80];
                std::snprintf(t, sizeof(t), "%s %.0f %.0f", op, static_cast<double>(px + dx), static_cast<double>(py));
                return std::string(t);
            };
            A.push_back({"path_field_drag", {p("move", 0.f), p("down", 0.f), p("move", 15.f), p("move", 40.f), p("up", 40.f)}, pick(0)});
        } else {
            log::info("edit_test mesh path_field_drag SKIP: no FEDITOR_EDIT_FIELD");
        }
        for (auto& [name, l] : emt_file_acts("path")) A.push_back({(name[0] == '=' ? name.substr(1) : name), l, pick(0), name[0] == '='});
    };
    const auto emt_bytes_of = [](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(f)), {});
    };
    // once a frame, from the drawing of the panels
    auto edit_test_mesh_tick = [&]() {
        static const bool on = [] {
            const char* e = std::getenv("FEDITOR_EDIT_TEST");
            return e && std::string(e) == "mesh";
        }();
        if (!on || emt.phase == 99) return;
        auto& T = emt;
        ++T.frame;
        if (T.wait > 0) {
            --T.wait;
            return;
        }
        const auto keys = [&](const std::vector<std::string>& l) {
            for (const auto& s : l) ui::ui_auto_push(s);
        };
        const auto done = [&]() {
            log::info("edit_test mesh slowest action " + std::to_string(T.slowest) + " ms, history " + std::to_string(T.bytes / 1024) + " KB at most");
            log::info("edit_test mesh DONE ok=" + std::to_string(T.ok) + " fail=" + std::to_string(T.bad));
            T.phase = 99;
            mesh_mark_saved();
            sco_path_edit.dirty = false; // (nothing asks at the way out)
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        };
        const auto next = [&]() {
            ++T.phase;
            T.i = T.sub = T.rep = 0;
            T.wait = 5;
        };
        const auto note_bytes = [&]() {
            std::size_t b = 0;
            for (const auto& u : mesh_edit.undo) b += u.bytes;
            T.bytes = (std::max)(T.bytes, b);
        };
        switch (T.phase) {
        case 0: { // into the mesh editor (what its button leaves set)
            if (T.frame < 400 || view_only) {
                if (T.frame == 1200) emt_say("start", "the map is open to look at only"), done();
                return;
            }
            const char* seed = std::getenv("FEDITOR_EDIT_SEED");
            const char* dir = std::getenv("FEDITOR_EDIT_DIR");
            const char* sco_file = std::getenv("FEDITOR_EDIT_SCO");
            T.rnd.seed(static_cast<unsigned>(seed ? std::atoi(seed) : 1));
            if (dir) T.dir = std::filesystem::u8path(dir);
            if (sco_file) T.sco = std::filesystem::u8path(sco_file);
            T.x = camera.target_x, T.y = camera.target_y, T.z = sample_terrain_editor_xy(T.x, T.y);
            edit_mode = EditMode::Mesh;
            mesh_mark_saved();
            emt_make_acts();
            return next();
        }
        case 1: // each one
            if (T.i >= static_cast<int>(T.acts.size())) return next();
            emt_run(T.acts[static_cast<std::size_t>(T.i)]);
            if (const auto& a = T.acts[static_cast<std::size_t>(T.i)]; a.nothing && !mesh_edit.undo.empty()) { // (and the steps to redo stay)
                mesh_undo_face();
                emt_run({a.name + "_with_redo", a.go, true});
                mesh_redo_face();
            }
            ++T.i;
            note_bytes();
            return;
        case 2: { // a long random run
            if (T.sub == 0) {
                mesh_history_clear();
                mesh_mark_saved();
                T.trail.clear();
                T.trail.emplace_back(0, emt_print());
                T.sub = 1;
            }
            // (in parts: what goes past the longest history would push its first steps out, and those cannot be compared)
            if (T.i < 220 && mesh_edit.undo.size() + 8 <= 256) {
                ++T.i;
                // (few of the ones that make it grow: the mesh stays small enough to be compared at every step)
                if (mesh_edit.faces.size() > 3000) emt_faces(2500), mesh_delete_sel();
                else if (mesh_edit.sel_faces.empty() && T.rnd() % 2) emt_faces(3);
                T.trail.emplace_back(mesh_edit.undo.size(), emt_print());
                T.acts[T.rnd() % T.acts.size()].go();
                if (mesh_xform.active) mesh_xform_confirm();
                // (new measures of a shape take the steps after it away)
                while (!T.trail.empty() && T.trail.back().first > mesh_edit.undo.size()) T.trail.pop_back();
                T.trail.emplace_back(mesh_edit.undo.size(), emt_print());
                note_bytes();
                return;
            }
            // all of it back, 20 more, all of it again, 20 more
            const auto total = mesh_edit.undo.size();
            std::string why;
            for (std::size_t k = T.trail.size(); k-- > 0;) { // (to the end after a failure too: what comes next starts from nothing)
                while (mesh_edit.undo.size() > T.trail[k].first) mesh_undo_face();
                // (some made no step: of those with the same length the last is what was there)
                if (k + 1 < T.trail.size() && T.trail[k + 1].first == T.trail[k].first) continue;
                if (const auto d = emt_diff(T.trail[k].second, emt_print()); why.empty() && !d.empty()) why = "at step " + std::to_string(T.trail[k].first) + ": " + d;
            }
            if (why.empty() && !mesh_edit.undo.empty()) why = "there are still " + std::to_string(mesh_edit.undo.size()) + " steps";
            emt_say("random_undo_all of " + std::to_string(total), why);
            const auto p0 = emt_print();
            for (int k = 0; k < 20; ++k) mesh_undo_face();
            emt_say("undo_20_more", emt_diff(p0, emt_print()));
            emt_say("undone_all_is_not_changed", mesh_edit.dirty ? "it still says there are changes to save" : "");
            why.clear();
            for (std::size_t k = 0; k < T.trail.size(); ++k) {
                while (mesh_edit.undo.size() < T.trail[k].first && !mesh_edit.redo.empty()) mesh_redo_face();
                if (k + 1 < T.trail.size() && T.trail[k + 1].first == T.trail[k].first) continue;
                if (const auto d = emt_diff(T.trail[k].second, emt_print()); why.empty() && !d.empty()) why = "at step " + std::to_string(T.trail[k].first) + ": " + d;
            }
            emt_say("random_redo_all", why);
            const auto p1 = emt_print();
            for (int k = 0; k < 20; ++k) mesh_redo_face();
            emt_say("redo_20_more", emt_diff(p1, emt_print()));
            if (T.i < 220) {
                T.sub = 0;
                return;
            }
            for (std::size_t k = 0; k < total / 2; ++k) mesh_undo_face();
            emt_shape(editor::kShapeCube, 20.f);
            const auto p2 = emt_print();
            const bool left = !mesh_edit.redo.empty();
            for (int k = 0; k < 5; ++k) mesh_redo_face();
            emt_say("new_after_undo_drops_redo", left ? "there were still steps to redo" : emt_diff(p2, emt_print()));
            for (int k = 0; k < 6; ++k) mesh_undo_face();
            const auto n_redo = mesh_edit.redo.size();
            emt_faces(1);
            emt_say("picking_after_undo_drops_redo", n_redo && !mesh_edit.redo.empty() ? "there were still steps to redo" : "");
            return next();
        }
        case 3: { // many at once
            const int counts[] = {10, 200, 2000};
            if (T.i >= 3) return next();
            const int n = counts[T.i++];
            mesh_toggle_select_all();
            if (mesh_edit.sel_verts.empty() && mesh_edit.sel_edges.empty() && mesh_edit.sel_faces.empty()) mesh_toggle_select_all();
            mesh_delete_sel();
            for (int k = 0; static_cast<int>(mesh_edit.faces.size()) < n && k < 40; ++k) emt_shape(n > 100 ? editor::kShapeSphere : editor::kShapeCube, static_cast<float>(k) * 3.f, n > 1000 ? 40 : 16);
            const std::string s = "_" + std::to_string(n) + "_faces";
            const auto timed = [&](const std::string& name, std::function<void()> go) {
                T.slowest = 0.0;
                emt_run({name + s, std::move(go), false});
                log::info("edit_test mesh time " + name + s + " " + std::to_string(T.slowest) + " ms");
                note_bytes();
            };
            timed("pick", [&, n] { emt_faces((std::max)(n, 100)); });
            timed("move", [&] { mesh_xform_begin(0), emt_drag("2", 0, 1); });
            timed("rotate", [&] { mesh_xform_begin(1), emt_drag("20", 2, 1); });
            timed("duplicate", [&] { mesh_duplicate(false), emt_drag("1", 1, 1); });
            timed("delete", [&] { mesh_delete_sel(); });
            return;
        }
        case 4: // Ctrl+Z / Ctrl+Y as keys, one after the other, and in the middle of a G
            if (T.sub == 0) {
                emt_shape(editor::kShapeCube, 0.f);
                T.trail.clear();
                T.trail.emplace_back(mesh_edit.undo.size(), emt_print());
                keys({"move " + std::to_string(static_cast<int>(ImGui::GetIO().DisplaySize.x * 0.5f)) + " " + std::to_string(static_cast<int>(ImGui::GetIO().DisplaySize.y * 0.5f)),
                      "vk G", "vk X", "vk 2", "vk enter", "wait 0.2"});
                T.sub = 1;
                return;
            }
            if (!ui::ui_auto_idle()) return;
            if (T.sub == 1) {
                T.trail.emplace_back(mesh_edit.undo.size(), emt_print());
                if (T.trail[1].first != T.trail[0].first + 1) {
                    emt_say("keys_move", "G X 2 Enter left " + std::to_string(T.trail[1].first) + " steps, there were " + std::to_string(T.trail[0].first));
                    return next();
                }
                emt_say("keys_move", "");
                keys({"vk ctrl+Z", "wait 0.1"});
                T.sub = 2;
            } else if (T.sub == 2) {
                emt_say("keys_ctrl_z", emt_diff(T.trail[0].second, emt_print()));
                keys({"vk ctrl+Y", "wait 0.1"});
                T.sub = 3;
            } else if (T.sub == 3) {
                emt_say("keys_ctrl_y", emt_diff(T.trail[1].second, emt_print()));
                keys({"vk ctrl+Z", "vk ctrl+Y", "vk ctrl+Z", "vk ctrl+Y", "vk ctrl+Z", "vk ctrl+shift+Z", "wait 0.1"});
                T.sub = 4;
            } else if (T.sub == 4) {
                emt_say("keys_back_and_forth", emt_diff(T.trail[1].second, emt_print()));
                keys({"vk G", "vk Y", "vk 5", "vk ctrl+Z", "wait 0.1"});
                T.sub = 5;
            } else if (T.sub == 5) {
                emt_say("keys_ctrl_z_during_g", mesh_xform.active ? "the G is still going" : emt_diff(T.trail[1].second, emt_print()));
                if (mesh_xform.active) mesh_xform_cancel();
                keys({"vk G", "vk Y", "vk 5", "vk del", "wait 0.1"});
                T.sub = 6;
            } else {
                emt_say("keys_del_during_g", mesh_xform.active ? "the G is still going" : "");
                if (mesh_xform.active) mesh_xform_cancel();
                T.phase = 8;
                return next();
            }
            return;
        case 9: { // everything again with the keys and the mouse, each one three times back and forth
            if (!ui::ui_auto_idle()) return;
            if (T.i == 0 && T.sub == 0) {
                mesh_toggle_select_all();
                if (mesh_edit.sel_verts.empty() && mesh_edit.sel_edges.empty() && mesh_edit.sel_faces.empty()) mesh_toggle_select_all();
                mesh_delete_sel();
                mesh_history_clear();
                emt_make_ui_acts();
                keys({"wait 0.5", "shot mesh"}); // (where the panel's buttons are, for FEDITOR_EDIT_ACTS)
                T.sub = 1;
                return;
            }
            if (T.i >= static_cast<int>(T.uacts.size())) {
                T.phase = 4;
                return next();
            }
            const auto& a = T.uacts[static_cast<std::size_t>(T.i)];
            const auto again = [&](std::size_t n, const char* key) {
                for (std::size_t k = 0; k < n; ++k) ui::ui_auto_push(key);
                ui::ui_auto_push("wait 0.15");
                T.wait = 4;
            };
            const auto over = [&](const std::string& why) {
                emt_say(a.name, why);
                if (!why.empty()) {
                    std::string l;
                    for (const auto& s : T.now) l += (l.empty() ? "" : "; ") + s;
                    log::info("edit_test mesh orders of " + a.name + ": " + l);
                    ui::ui_auto_push("shot fail_" + a.name);
                }
                ++T.i, T.sub = 1, T.rep = 0, T.wait = 6;
            };
            if (T.sub <= 1) {
                keys(a.prep);
                keys({"wait 0.2"});
                T.sub = 2, T.wait = 4;
            } else if (T.sub == 2) {
                T.trail.clear();
                T.trail.emplace_back(mesh_edit.undo.size(), emt_print());
                T.now = a.keys();
                keys(T.now);
                keys({"wait 0.25"});
                T.sub = 3, T.wait = 4;
            } else if (T.sub == 3) {
                const char* going = mesh_xform.active ? "a move" : mesh_edit.loopcut_on ? "the loop cut" : mesh_edit.knife_on ? "the knife" : mesh_trace.on ? "the outline" : mesh_edit.circle_sel ? "the circle" : nullptr;
                if (going) {
                    if (mesh_xform.active) mesh_xform_cancel();
                    mesh_loopcut_cancel(), mesh_knife_cancel(), mesh_trace_cancel();
                    mesh_edit.circle_sel = false;
                    return over(std::string(going) + " is still going");
                }
                if (edit_mode != EditMode::Mesh) {
                    edit_mode = EditMode::Mesh;
                    return over("it left the mesh editor");
                }
                T.trail.emplace_back(mesh_edit.undo.size(), emt_print());
                T.n1 = T.trail[1].first - (std::min)(T.trail[1].first, T.trail[0].first);
                const auto d = emt_diff(T.trail[0].second, T.trail[1].second);
                if (a.nothing) return over(!d.empty() ? "was to change nothing: " + d : T.n1 ? "left " + std::to_string(T.n1) + " steps" : "");
                if (T.n1 == 0) return over(!d.empty() ? "changed without a step to undo: " + d : a.must ? "it changed nothing" : "");
                if (a.steps && T.n1 != a.steps) return over("it is " + std::to_string(T.n1) + " steps to undo, was to be " + std::to_string(a.steps));
                again(T.n1, "vk ctrl+Z");
                T.sub = 4;
            } else if (T.sub == 4) {
                if (const auto d = emt_diff(T.trail[0].second, emt_print()); !d.empty()) return over("Ctrl+Z " + std::to_string(T.rep) + ": " + d);
                again(T.n1, "vk ctrl+Y");
                T.sub = 5;
            } else {
                if (const auto d = emt_diff(T.trail[1].second, emt_print()); !d.empty()) return over("Ctrl+Y " + std::to_string(T.rep) + ": " + d);
                if (++T.rep >= 3) return over("");
                again(T.n1, "vk ctrl+Z");
                T.sub = 4;
            }
            return;
        }
        case 5: { // saved as an object, taken back, opened again
            if (T.dir.empty()) {
                log::info("edit_test mesh save SKIP: no FEDITOR_EDIT_DIR");
                return next();
            }
            if (T.sub == 0) {
                mesh_history_clear();
                emt_shape(editor::kShapeCylinder, 0.f);
                const auto p0 = emt_print();
                const auto n_obj = edit_objects.size();
                std::snprintf(mesh_edit.bake_name, sizeof(mesh_edit.bake_name), "zz137_mesh");
                mesh_bake_sco_to(T.dir);
                if (edit_objects.size() != n_obj + 1) {
                    emt_say("save_object", "no object came of it");
                    return next();
                }
                T.oid = edit_objects.back().id;
                emt_say("save_object", mesh_edit.dirty || !mesh_edit.faces.empty() ? "the mesh is still there or says it is not saved" : "");
                const auto p1 = emt_print();
                mesh_undo_face();
                auto q = emt_print();
                emt_say("save_object_undo", emt_diff(p0, q));
                mesh_redo_face();
                emt_say("save_object_redo", emt_diff(p1, emt_print()));
                if (mesh_edit.dirty || !try_exit_mesh()) {
                    emt_say("leave_mesh", "it does not leave");
                    return done();
                }
                T.sub = 1, T.wait = 20;
                return;
            }
            const auto there = [&]() {
                int n = 0, g = 0;
                for (const auto& o : edit_objects) n += o.id == T.oid;
                for (const auto& sp : scene_places) g += sp.alive && sp.object_id == T.oid;
                return n * 1000 + g;
            };
            if (T.sub == 1) {
                T.i = there();
                emt_say("object_on_the_map", T.i / 1000 != 1 ? "the object is not there" : T.i % 1000 == 0 ? "DRAWN: nothing of it" : "");
                T.rep = 0;
                T.sub = 2;
            }
            // the map's own step, ten times
            if (T.sub == 2) {
                if (T.rep >= 10) {
                    emt_say("map_undo_redo_of_the_object", "");
                    T.sub = 4;
                    return;
                }
                history_step_wanted = -1, T.sub = 3, T.wait = 6;
                return;
            }
            if (T.sub == 3) {
                if (there() != 0) return emt_say("map_undo_of_the_object", "it is still there (" + std::to_string(there()) + ")"), T.sub = 4, void();
                history_step_wanted = 1, T.sub = 5, T.wait = 6;
                return;
            }
            if (T.sub == 5) {
                if (there() != T.i) return emt_say("map_redo_of_the_object", "was " + std::to_string(T.i) + ", is " + std::to_string(there())), T.sub = 4, void();
                ++T.rep, T.sub = 2;
                return;
            }
            // the .o3d opened, changed, saved, taken back
            std::filesystem::path o3d_file;
            for (const auto& o : edit_objects)
                if (o.id == T.oid)
                    if (const auto* sc = sco::load_sco(o.sco_path); sc && !sc->meshes.empty()) o3d_file = sc->meshes.front().mesh_file;
            edit_mode = EditMode::Mesh;
            if (o3d_file.empty() || !mesh_load_o3d(o3d_file)) {
                emt_say("open_o3d", "it does not open");
                return next();
            }
            const auto p0 = emt_print();
            emt_say("open_o3d", mesh_edit.dirty ? "just opened and it says there are changes" : "");
            mesh_toggle_select_all();
            const auto n0 = mesh_edit.undo.size();
            mesh_xform_begin(0), emt_drag("3", 0, 1);
            const auto n1 = mesh_edit.undo.size();
            const auto p1 = emt_print();
            mesh_save_o3d();
            emt_say("save_o3d", mesh_edit.dirty ? "saved and it says there are changes" : "");
            for (auto k = n0; k < n1; ++k) mesh_undo_face();
            emt_say("undo_after_save", mesh_edit.dirty ? "" : "back to before the save and it says there is nothing to save");
            for (auto k = n0; k < n1; ++k) mesh_redo_face();
            emt_say("redo_after_save", mesh_edit.dirty ? "the saved mesh again and it says there are changes" : "");
            if (mesh_load_o3d(o3d_file)) {
                // (what the file holds is the moved one: the same faces, every vertex in one of its places)
                const auto p2 = emt_print();
                std::string why;
                if (p2.m.faces.size() != p1.m.faces.size()) why = "faces " + std::to_string(p1.m.faces.size()) + " -> " + std::to_string(p2.m.faces.size());
                for (const auto& v : p2.m.verts) {
                    if (!why.empty()) break;
                    if (std::none_of(p1.m.verts.begin(), p1.m.verts.end(), [&](const MeshVert& w) { return std::fabs(v.x - w.x) + std::fabs(v.y - w.y) + std::fabs(v.z - w.z) < 0.02f; })) why = "a vertex is elsewhere";
                }
                emt_say("read_back_o3d", why);
            } else {
                emt_say("read_back_o3d", "it does not open");
            }
            (void)p0;
            if (!mesh_edit.dirty) (void)try_exit_mesh();
            return next();
        }
        case 6: // the .sco of the test, its path editor
            if (T.sco.empty()) {
                log::info("edit_test mesh paths SKIP: no FEDITOR_EDIT_SCO");
                return done();
            }
            if (T.sub == 0) {
                if (edit_mode == EditMode::Mesh) edit_mode = EditMode::None;
                push_undo("edit_test_object");
                map::MapObjectInst o{};
                o.id = next_object_id();
                o.sco_path = T.sco;
                o.position.x = T.x, o.position.y = T.y, o.position.z = 0.f;
                edit_objects.push_back(o);
                transient_objects.push_back(o);
                T.oid = o.id;
                selected_object = static_cast<int>(edit_objects.size()) - 1;
                selected_spline = -1;
                spawn_editor_object_gpu(edit_objects.back());
                refresh_editor_lists();
                show_path_rails = true;
                T.sub = 1, T.wait = 60;
                return;
            }
            if (T.sub == 1) {
                selected_object = -1;
                for (std::size_t k = 0; k < edit_objects.size(); ++k)
                    if (edit_objects[k].id == T.oid) selected_object = static_cast<int>(k);
                enter_sco_path_from_selection(false);
                if (!sco_path_edit.active || sco_path_edit.paths.size() < 3) {
                    emt_say("path_editor", "it does not open, or the test's .sco has less than three paths");
                    return done();
                }
                (void)sco_path_save(); // (written once as the editor writes it: what comes after is compared with this)
                T.file0 = emt_bytes_of(T.sco);
                T.steps = undo_stack.size();
                keys({"wait 1", "shot paths"}); // (where the fields are, for FEDITOR_EDIT_FIELD)
                T.sub = 2, T.wait = 30;
                return;
            }
            // (the map's own lines come in behind: those of the object are the last ones)
            if (emt_path_print().drawn.size() != sco_path_edit.paths.size() && ++T.rep < 1800) return;
            emt_make_path_acts();
            T.ptrail = {emt_path_print()};
            return next();
        case 7: { // each one, with keys: before, after, Ctrl+Z and Ctrl+Y three times
            if (T.i >= static_cast<int>(T.pacts.size())) return next();
            const auto& a = T.pacts[static_cast<std::size_t>(T.i)];
            if (!ui::ui_auto_idle()) return;
            const auto skip = [&](const std::string& why) {
                emt_say(a.name, why);
                if (edit_mode != EditMode::None) keys({"vk esc"});
                ++T.i, T.sub = 0, T.rep = 0, T.wait = 10;
            };
            if (T.sub == 0) {
                keys({"wait 0.5"}); // (a second A or N close to the first is another command)
                if (a.name.find("delete_2") == std::string::npos) a.go();
                T.sub = 1, T.wait = 4;
            } else if (T.sub == 1) {
                T.pa = emt_path_print();
                T.steps = undo_stack.size();
                if (a.name.find("delete_2") != std::string::npos) a.go(), T.pa.sel = sco_path_edit.sel;
                keys(a.keys);
                keys({"wait 0.3"});
                T.sub = 2, T.wait = 6;
            } else if (T.sub == 2) {
                if (edit_mode != EditMode::None) return skip("a move is still going");
                T.pb = emt_path_print();
                const auto d = emt_path_diff(T.pa, T.pb);
                const auto n = undo_stack.size();
                if (a.nothing) return skip(!d.empty() ? "was to change nothing: " + d : n != T.steps ? "left a step" : "");
                if (d.empty()) return skip(a.must ? "it changed nothing" : "");
                if (n == T.steps && n < kMaxUndo) return skip("changed without a step to undo: " + d);
                keys({"vk ctrl+Z", "wait 0.15"});
                T.sub = 3, T.wait = 6;
            } else if (T.sub == 3) {
                if (const auto d = emt_path_diff(T.pa, emt_path_print()); !d.empty()) return skip("undo " + std::to_string(T.rep) + ": " + d);
                keys({"vk ctrl+Y", "wait 0.15"});
                T.sub = 4, T.wait = 6;
            } else {
                if (const auto d = emt_path_diff(T.pb, emt_path_print()); !d.empty()) return skip("redo " + std::to_string(T.rep) + ": " + d);
                if (++T.rep >= 3) {
                    T.ptrail.push_back(T.pb);
                    return skip("");
                }
                keys({"vk ctrl+Z", "wait 0.15"});
                T.sub = 3, T.wait = 6;
            }
            return;
        }
        case 8: // all back until the editor of paths is as it was opened, the file saved is the same
            if (!ui::ui_auto_idle()) return;
            if (T.sub == 0) {
                T.ptrail.front().sel = sco_path_edit.sel; // (which one was picked at the beginning is no step)
                const bool same = emt_path_diff(T.ptrail.front(), emt_path_print()).empty();
                if (!same && T.rep++ < 60 && sco_path_edit.active && !undo_stack.empty()) {
                    history_step_wanted = -1, T.wait = 6;
                    return;
                }
                emt_say("paths_undo_all", same ? "" : sco_path_edit.active ? emt_path_diff(T.ptrail.front(), emt_path_print()) : "the path editor closed before getting there");
                emt_say("paths_undone_not_changed", sco_path_edit.dirty ? "it still says there are changes to save" : "");
                if (sco_path_edit.active && sco_path_save()) emt_say("paths_file_the_same", emt_bytes_of(T.sco) == T.file0 ? "" : "the .sco is not as at the beginning");
                T.sub = 1, T.rep = 0;
                return;
            }
            if (T.sub == 1) {
                if (!redo_stack.empty() && T.rep++ < 60) {
                    history_step_wanted = 1, T.wait = 6;
                    return;
                }
                T.ptrail.back().sel = sco_path_edit.sel;
                emt_say("paths_redo_all", emt_path_diff(T.ptrail.back(), emt_path_print()));
                if (sco_path_edit.active && sco_path_save()) {
                    const auto* sc = sco::load_sco(T.sco);
                    const auto& r = sc ? (sc->paths_raw.empty() ? sc->paths : sc->paths_raw) : sco_path_edit.paths;
                    std::string why = !sc ? "it does not open" : r.size() != sco_path_edit.paths.size() ? "paths " + std::to_string(sco_path_edit.paths.size()) + " -> " + std::to_string(r.size()) : "";
                    for (std::size_t k = 0; why.empty() && k < r.size(); ++k)
                        if (std::fabs(r[k].x - sco_path_edit.paths[k].x) + std::fabs(r[k].y - sco_path_edit.paths[k].y) + std::fabs(r[k].length - sco_path_edit.paths[k].length) > 0.02f)
                            why = "path " + std::to_string(k) + " is elsewhere";
                    emt_say("paths_read_back", why);
                    // out, then Ctrl+Z on the map: back into the editor of paths, and out again with the file's own lines
                    (void)try_exit_sco_path_edit();
                    emt_say("paths_leave", sco_path_edit.active ? "it does not leave" : "");
                }
                T.pa = emt_path_print();
                T.sub = 2, T.rep = 0, T.wait = 30;
                return;
            }
            if (T.sub == 2) {
                history_step_wanted = -1, T.sub = 3, T.wait = 10;
                return;
            }
            if (T.sub == 3) {
                emt_say("map_undo_opens_paths", sco_path_edit.active ? "" : "the step of a path was undone without showing it");
                history_step_wanted = 1, T.sub = 4, T.wait = 30;
                return;
            }
            emt_say("map_redo_after_leaving", emt_path_diff(T.pa, emt_path_print()));
            return done();
        default: return done();
        }
    };
