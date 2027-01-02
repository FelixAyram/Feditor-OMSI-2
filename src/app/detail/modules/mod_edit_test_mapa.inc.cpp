    // ===== Prueba exhaustiva de edición, parte "mapa" (FEDITOR_EDIT_TEST=mapa, FEDITOR_EDIT_SEED=n) =====================
    // Splines, objetos, grupos, copiar / pegar, reemplazar, partir, borrar, de a 1, 10, 200 y 2000 a la vez, siempre por el
    // mismo camino que la interfaz: los pedidos del panel (el `ev` del cuadro, edit_test_mapa_inject) y las teclas como el
    // guion de interfaz (ui::ui_auto_push: "vk del", "vk ctrl+z", "click x y"); el deshacer / rehacer de los botones
    // (history_step_wanted) y el del teclado. Sólo la selección se pone a mano (sería un clic en el 3D).
    // Por cada acción: huella antes, acción, huella después; deshacer = antes; rehacer = después; 10 veces. Después tandas
    // al azar por semilla, deshacer y rehacer TODO y de más, rama de rehacer perdida, Ctrl+Z / Ctrl+Y seguidos, deshacer en
    // medio de un arrastre, 10 / 200 / 2000 a la vez con ms y memoria de la pila, guardar y comparar archivos.
    // Registro: "edit_test mapa <accion> OK|FAIL: ..." y al final "edit_test mapa DONE ok=N fail=M". FEDITOR_EDIT_TEST=
    // mapa_verifica: vuelve a cargar lo guardado y lo compara con la huella que dejó la corrida anterior.
    // Apagado: una comparación por cuadro.
    struct EtFp {
        std::map<std::int32_t, std::string> o, s, a, sa; // datos por id
        std::map<std::int32_t, std::string> dro;         // lo que se dibuja: de qué .sco es cada malla viva (ids de la prueba)
        std::map<std::int32_t, int> drs;                 // mallas vivas por spline (ids de la prueba)
        std::string grp, del;
    };
    struct EtMapa {
        int mode = -1; // -1 sin leer, 0 apagada, 1 prueba, 2 verifica
        bool started = false, finished = false;
        std::uint32_t seed = 1;
        int frame = 0, wait_frames = 0, settle_frames = 0;
        int place_wait = 0, place_tries = 0; // a paste waiting for its click
        int ev_frame = 0;                    // the frame the panel event was asked in (it goes out in a later one)
        std::deque<std::function<bool()>> q;                  // pasos: cada uno se llama una vez por cuadro hasta dar true
        std::function<void(ui::EditorSidePanelState&)> ev_fn; // los pedidos del panel del próximo cuadro
        int ok = 0, fail = 0;
        std::vector<std::int32_t> objs, spls; // objetos / splines cerca de la cámara, de los más cercanos a los más lejanos
        std::set<std::int32_t> track_o, track_s;
        std::set<std::int32_t> undrawn_seen; // streets already reported without a mesh
        // catalog case: the streets placed and the .sli each one has to have
        std::vector<std::pair<std::int32_t, std::filesystem::path>> cat_placed;
        std::filesystem::path cat_a, cat_b, cat_c; // (c: the one the selected street does not have)
        std::size_t cat_undo0 = 0;
        EtFp cat_before;
        std::filesystem::path other_sco, other_sli;
        std::map<std::string, std::string> files0, files_act;
        std::map<std::string, std::string> raw0, raw_saved0; // the bytes: at the start, and saved with no edit
        std::filesystem::path out_dir;
        std::mt19937 rng{1};
        EtFp before, after;
        std::vector<EtFp> chain;
        std::vector<char> chain_known; // false: a state the test could not see (an action that left two steps)
        std::vector<std::string> chain_names; // the action that made each state
        std::size_t undo0 = 0;
        int undone = 0;      // undo-all: steps really undone
        bool capped = false; // undo-all: the stack ran out before the start
        double t0 = 0.0;
        std::string cur;
    };
    EtMapa etm;
    auto et_fmt = [](const char* f, auto... a) {
        char b[512];
        std::snprintf(b, sizeof(b), f, a...);
        return std::string(b);
    };
    auto et_fp = [&]() -> EtFp {
        EtFp f;
        for (const auto& o : edit_objects) {
            std::string str;
            for (const auto& x : o.strings) str += x + "|";
            f.o[o.id] = et_fmt("sco=%s x=%.3f y=%.3f z=%.3f hdg=%.2f pitch=%.2f bank=%.2f vp=%d al=%d str=%s",
                               omsi::path_utf8(o.sco_path.filename()).c_str(), o.position.x, o.position.y, o.position.z,
                               o.rotation_deg.x, o.rotation_deg.y, o.rotation_deg.z, o.varparent_id,
                               o.align_terrain ? 1 : 0, str.c_str());
        }
        for (const auto& s : edit_splines)
            f.s[s.id] = et_fmt("sli=%s x=%.3f y=%.3f z=%.3f hdg=%.2f len=%.3f r=%.3f g0=%.3f g1=%.3f dh=%.3f c0=%.3f c1=%.3f "
                               "k0=%.3f k1=%.3f mir=%d align=%d prev=%d next=%d",
                               omsi::path_utf8(s.sli_path.filename()).c_str(), s.position.x, s.position.y, s.position.z, s.heading_deg,
                               s.length, s.radius, s.start_grad, s.end_grad, s.delta_height, s.cant_start, s.cant_end,
                               s.skew_start, s.skew_end, s.mirror ? 1 : 0, static_cast<int>(s.terrain_align), s.prev_id,
                               s.next_id);
        for (const auto& a : edit_attachments)
            f.a[a.child_id] = et_fmt("parent=%d point=%d", a.parent_id, a.attach_point_index);
        for (const auto& e : edit_spline_attachments)
            f.sa[e.att.instance_id] = et_fmt("spl=%d idx=%d x=%.3f y=%.3f along=%.3f", e.parent_spline_id, e.att.spline_index,
                                             e.att.offset_x, e.att.offset_y, e.att.offset_along);
        auto ids = [](std::vector<std::int32_t> v) {
            std::sort(v.begin(), v.end());
            std::string r;
            for (auto i : v) r += std::to_string(i) + ",";
            return r;
        };
        f.grp = "obj:" + ids(group_sel_obj_ids) + " spl:" + ids(group_sel_spl_ids);
        f.del = "obj:" + ids({editor_deleted_object_ids.begin(), editor_deleted_object_ids.end()}) +
                " spl:" + ids({editor_deleted_spline_ids.begin(), editor_deleted_spline_ids.end()});
        {
            std::map<std::int32_t, std::vector<std::string>> lab;
            for (const auto& sp : scene_places)
                if (sp.alive && etm.track_o.count(sp.object_id)) {
                    const auto sp1 = sp.label.rfind(' '); // (the label ends with the .sco the mesh came from)
                    lab[sp.object_id].push_back(sp1 == std::string::npos ? sp.label : sp.label.substr(sp1 + 1));
                }
            for (auto id : etm.track_o) {
                auto& v = lab[id];
                std::sort(v.begin(), v.end());
                std::string t = std::to_string(v.size()) + ":";
                for (std::size_t i = 0; i < v.size(); ++i)
                    if (i == 0 || v[i] != v[i - 1]) t += v[i] + ",";
                f.dro[id] = t;
            }
        }
        for (auto id : etm.track_s) {
            const auto* g = find_spline_gpu(id);
            const map::SplineInst* sp = nullptr;
            for (const auto& x : edit_splines)
                if (x.id == id) sp = &x;
            // (-1: outside the visual radius at this moment - selecting one item moves the camera to it, and what the
            //  streaming draws out there is not undo state)
            f.drs[id] = sp && !visual_in_radius_spline(*sp) ? -1 : (g && g->alive) ? static_cast<int>(g->chunks.size()) : 0;
        }
        return f;
    };
    // The first difference: "<what> id=<id>: <field> <a> -> <b>" (empty: equal)
    auto et_diff = [](const EtFp& a, const EtFp& b, bool draw) -> std::string {
        auto map_diff = [](const char* what, const auto& x, const auto& y) -> std::string {
            for (const auto& [k, v] : x) {
                const auto it = y.find(k);
                if (it == y.end()) return std::string(what) + " id=" + std::to_string(k) + " ya no esta";
                if (it->second == v) continue;
                if constexpr (std::is_same_v<std::decay_t<decltype(v)>, std::string>) {
                    // the first field (token) that differs
                    std::istringstream sa(v), sb(it->second);
                    std::string ta, tb;
                    while (sa >> ta && sb >> tb)
                        if (ta != tb) return std::string(what) + " id=" + std::to_string(k) + ": " + ta + " -> " + tb;
                    return std::string(what) + " id=" + std::to_string(k) + ": " + v + " -> " + it->second;
                } else {
                    return std::string(what) + " id=" + std::to_string(k) + ": " + std::to_string(v) + " -> " + std::to_string(it->second);
                }
            }
            for (const auto& [k, v] : y)
                if (!x.count(k)) return std::string(what) + " id=" + std::to_string(k) + " aparecio";
            return {};
        };
        std::string d;
        if ((d = map_diff("objeto", a.o, b.o)).size()) return d;
        if ((d = map_diff("spline", a.s, b.s)).size()) return d;
        if ((d = map_diff("attachObj", a.a, b.a)).size()) return d;
        if ((d = map_diff("splineAttachement", a.sa, b.sa)).size()) return d;
        // (not the selection: undo / redo keep what is selected now - 1.35, "lo que tenias seleccionado sigue seleccionado" -
        //  while a step holds the selection made for the action after it)
        if (a.del != b.del) return "borrados " + a.del.substr(0, 80) + " -> " + b.del.substr(0, 80);
        if (draw) {
            // (ids join the drawn print as the test touches them: one it did not know yet had no meshes)
            auto draw_diff = [](const char* what, const auto& x, const auto& y, auto none) -> std::string {
                std::set<std::int32_t> keys;
                for (const auto& kv : x) keys.insert(kv.first);
                for (const auto& kv : y) keys.insert(kv.first);
                auto txt = [](const auto& v) {
                    if constexpr (std::is_same_v<std::decay_t<decltype(v)>, std::string>) return v;
                    else return std::to_string(v);
                };
                for (const auto k : keys) {
                    const auto ix = x.find(k), iy = y.find(k);
                    // (an id the test started following later is in one state only: unknown in the other, not "no mesh")
                    if (ix == x.end() || iy == y.end()) continue;
                    const auto vx = ix == x.end() ? none : ix->second, vy = iy == y.end() ? none : iy->second;
                    if constexpr (!std::is_same_v<std::decay_t<decltype(vx)>, std::string>)
                        if (vx < 0 || vy < 0) continue; // (outside the radius on one side)
                    if (vx != vy) return std::string(what) + " id=" + std::to_string(k) + ": " + txt(vx) + " -> " + txt(vy) + " (datos iguales)";
                }
                return {};
            };
            if ((d = draw_diff("mallas del objeto", a.dro, b.dro, std::string("0:"))).size()) return d;
            if ((d = draw_diff("mallas de la spline", a.drs, b.drs, 0)).size()) return d;
        }
        return {};
    };
    auto et_say = [&](const std::string& act, bool ok, const std::string& what) {
        (ok ? etm.ok : etm.fail)++;
        const std::string line = "edit_test mapa " + act + (ok ? " OK" : " FAIL") + (what.empty() ? "" : ": " + what);
        if (ok) log::info(line);
        else log::warn(line);
    };
    // Settled: no mesh still on its way, nothing streaming, no step of the script pending, no panel event pending
    auto et_settled = [&]() {
        return async_remesh_backlog() == 0 && undo_remesh_queue.empty() && !group_settle_busy() && !stream_busy() &&
               !sa_pause_lists && edit_mode == EditMode::None && marquee.phase == MarqueePhase::None && ui::ui_auto_idle() &&
               !etm.ev_fn && history_step_wanted == 0 && !save_job_active;
    };
    auto et_files = [&]() {
        std::map<std::string, std::string> h;
        std::error_code ec;
        // (the map the user has: with a working copy the editor writes that copy as it goes - group settle, tile unload -
        //  and only Save publishes into the live map)
        const std::filesystem::path dir = cfg.workspace && !cfg.workspace->actual_dir.empty() ? map::workspace_live_map_dir(*cfg.workspace)
                                                                                         : cfg.global.root;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (!e.is_regular_file()) continue;
            const auto ext = omsi::path_utf8(e.path().extension());
            if (ext != ".map" && ext != ".cfg" && ext != ".txt") continue;
            if (omsi::path_utf8(e.path().filename()).rfind(".omsi_f4", 0) == 0) continue; // (the editor's own settings)
            std::ifstream in(e.path(), std::ios::binary);
            std::string b((std::istreambuf_iterator<char>(in)), {});
            if (e.path().filename() == "global.cfg") {
                // ([NextIDCode] only goes up: the ids of what was made and undone are not given out again, on purpose)
                std::string t;
                for (std::size_t i = 0; i < b.size(); ++i)
                    if (b[i] != 0) t += b[i]; // (UTF-16: the ASCII part)
                const auto at = t.find("[NextIDCode]");
                if (at != std::string::npos) {
                    const auto l1 = t.find('\n', at), l2 = l1 == std::string::npos ? l1 : t.find('\n', l1 + 1);
                    t.erase(at, l2 == std::string::npos ? std::string::npos : l2 - at);
                }
                b = t;
            }
            std::uint64_t x = 1469598103934665603ull;
            for (unsigned char c : b) x = (x ^ c) * 1099511628211ull;
            h[omsi::path_utf8(e.path().filename())] = std::to_string(b.size()) + ":" + std::to_string(x);
        }
        return h;
    };
    auto et_files_diff = [](const std::map<std::string, std::string>& a, const std::map<std::string, std::string>& b) {
        std::string d;
        for (const auto& [k, v] : a) {
            const auto it = b.find(k);
            if (it == b.end()) d += k + " (borrado) ";
            else if (it->second != v) d += k + " ";
        }
        for (const auto& [k, v] : b)
            if (!a.count(k)) d += k + " (nuevo) ";
        return d;
    };
    // the files' bytes (same set et_files hashes)
    auto et_files_raw = [&]() {
        std::map<std::string, std::string> h;
        std::error_code ec;
        const std::filesystem::path dir = cfg.workspace && !cfg.workspace->actual_dir.empty() ? map::workspace_live_map_dir(*cfg.workspace)
                                                                                         : cfg.global.root;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (!e.is_regular_file()) continue;
            const auto ext = omsi::path_utf8(e.path().extension());
            if (ext != ".map" && ext != ".cfg" && ext != ".txt") continue;
            if (omsi::path_utf8(e.path().filename()).rfind(".omsi_f4", 0) == 0) continue;
            std::ifstream in(e.path(), std::ios::binary);
            h[omsi::path_utf8(e.path().filename())] = std::string((std::istreambuf_iterator<char>(in)), {});
        }
        return h;
    };
    // What changes, line by line, with the order ignored (a line that only moved is no change); the whole of it goes to
    // <out>/<tag>_diff.txt, the first lines to the log
    auto et_lines_diff = [&](const std::map<std::string, std::string>& a, const std::map<std::string, std::string>& b,
                             const std::string& tag) {
        auto lines = [](const std::string& raw) {
            std::string t;
            if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE) {
                for (std::size_t i = 2; i + 1 < raw.size(); i += 2) { // (UTF-16 LE: the ASCII part is enough to compare)
                    const unsigned v = static_cast<unsigned char>(raw[i]) | (static_cast<unsigned char>(raw[i + 1]) << 8);
                    t += v < 128 ? static_cast<char>(v) : '?';
                }
            } else {
                t = raw;
            }
            std::multiset<std::string> m;
            std::size_t p = 0;
            while (p <= t.size()) {
                std::size_t q = t.find('\n', p);
                if (q == std::string::npos) q = t.size();
                std::string l = t.substr(p, q - p);
                while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
                m.insert(l);
                p = q + 1;
            }
            return m;
        };
        std::string all, shortv;
        int shown = 0;
        std::set<std::string> names;
        for (const auto& kv : a) names.insert(kv.first);
        for (const auto& kv : b) names.insert(kv.first);
        for (const auto& n : names) {
            const auto ia = a.find(n), ib = b.find(n);
            if (ia != a.end() && ib != b.end() && ia->second == ib->second) continue;
            { // (both whole files too, to read each changed line in its place)
                if (ia != a.end()) std::ofstream(etm.out_dir / (tag + "_" + n + ".antes"), std::ios::binary) << ia->second;
                if (ib != b.end()) std::ofstream(etm.out_dir / (tag + "_" + n + ".despues"), std::ios::binary) << ib->second;
            }
            const auto la = ia == a.end() ? std::multiset<std::string>{} : lines(ia->second);
            const auto lb = ib == b.end() ? std::multiset<std::string>{} : lines(ib->second);
            std::vector<std::string> gone, added;
            std::set_difference(la.begin(), la.end(), lb.begin(), lb.end(), std::back_inserter(gone));
            std::set_difference(lb.begin(), lb.end(), la.begin(), la.end(), std::back_inserter(added));
            all += "== " + n + ": -" + std::to_string(gone.size()) + " +" + std::to_string(added.size()) +
                   (gone.empty() && added.empty() ? " (las mismas lineas en otro orden o codificacion)" : "") + "\n";
            for (const auto& l : gone) all += "- " + l + "\n";
            for (const auto& l : added) all += "+ " + l + "\n";
            shortv += n + " -" + std::to_string(gone.size()) + "/+" + std::to_string(added.size());
            for (std::size_t i = 0; i < gone.size() && shown < 6; ++i, ++shown) shortv += " [-" + gone[i].substr(0, 60) + "]";
            for (std::size_t i = 0; i < added.size() && shown < 12; ++i, ++shown) shortv += " [+" + added[i].substr(0, 60) + "]";
            shortv += "; ";
        }
        if (!all.empty()) {
            std::ofstream(etm.out_dir / (tag + "_diff.txt"), std::ios::binary) << all;
        }
        return shortv;
    };
    // The same files, line by line in place: numbers within max(1.2 mm, 2e-6 relative) or the same angle another turn
    // round, and [NextIDCode] left out (it only goes up). Empty: the same map. (A float written again is not always the
    // same last digit, and 308 deg may come back as -52.)
    auto et_files_close = [&](const std::map<std::string, std::string>& a, const std::map<std::string, std::string>& b) {
        auto text = [](const std::string& raw) {
            std::string t;
            if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE) {
                for (std::size_t i = 2; i + 1 < raw.size(); i += 2) {
                    const unsigned v = static_cast<unsigned char>(raw[i]) | (static_cast<unsigned char>(raw[i + 1]) << 8);
                    t += v < 128 ? static_cast<char>(v) : '?';
                }
            } else {
                t = raw;
            }
            std::vector<std::string> v;
            std::size_t p = 0;
            while (p <= t.size()) {
                std::size_t q = t.find('\n', p);
                if (q == std::string::npos) q = t.size();
                std::string l = t.substr(p, q - p);
                while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
                std::size_t s0 = 0;
                while (s0 < l.size() && (l[s0] == ' ' || l[s0] == '\t')) ++s0;
                v.push_back(l.substr(s0));
                p = q + 1;
            }
            return v;
        };
        auto num = [](const std::string& x, double& out) {
            if (x.empty()) return false;
            char* e = nullptr;
            out = std::strtod(x.c_str(), &e);
            return e && *e == 0;
        };
        std::string d;
        std::set<std::string> names;
        for (const auto& kv : a) names.insert(kv.first);
        for (const auto& kv : b) names.insert(kv.first);
        for (const auto& n : names) {
            const auto ia = a.find(n), ib = b.find(n);
            if (ia == a.end() || ib == b.end()) { d += n + (ia == a.end() ? " (nuevo) " : " (borrado) "); continue; }
            if (ia->second == ib->second) continue;
            const auto la = text(ia->second), lb = text(ib->second);
            if (la.size() != lb.size()) { d += n + " (" + std::to_string(la.size()) + " -> " + std::to_string(lb.size()) + " lineas) "; continue; }
            for (std::size_t i = 0; i < la.size(); ++i) {
                if (la[i] == lb[i]) continue;
                if (i > 0 && la[i - 1] == "[NextIDCode]") continue;
                double x = 0, y = 0;
                if (num(la[i], x) && num(lb[i], y)) {
                    const double tol = (std::max)(0.0012, 2e-6 * (std::max)(std::fabs(x), std::fabs(y)));
                    const double r = std::fmod(std::fabs(x - y), 360.0);
                    if (std::fabs(x - y) <= tol || (std::min)(r, 360.0 - r) <= tol) continue;
                }
                d += n + " linea " + std::to_string(i + 1) + ": " + la[i].substr(0, 60) + " -> " + lb[i].substr(0, 60) + "; ";
                break;
            }
        }
        return d;
    };
    // the selection as a click / marquee leaves it
    auto et_select = [&](const std::vector<std::int32_t>& oids, const std::vector<std::int32_t>& sids) {
        group_sel_obj.clear();
        group_sel_spl.clear();
        group_sel_obj_ids.clear();
        group_sel_spl_ids.clear();
        selected_object = selected_spline = -1;
        for (std::size_t i = 0; i < edit_objects.size(); ++i)
            if (std::find(oids.begin(), oids.end(), edit_objects[i].id) != oids.end()) {
                group_sel_obj.push_back(static_cast<int>(i));
                group_sel_obj_ids.push_back(edit_objects[i].id);
            }
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (std::find(sids.begin(), sids.end(), edit_splines[i].id) != sids.end()) {
                group_sel_spl.push_back(static_cast<int>(i));
                group_sel_spl_ids.push_back(edit_splines[i].id);
            }
        if (group_sel_obj.size() == 1 && group_sel_spl.empty()) {
            selected_object = group_sel_obj.front();
            group_sel_obj.clear();
            group_sel_obj_ids.clear();
            show_object_at(static_cast<std::size_t>(selected_object)); // (the panel follows, as with a click)
        } else if (group_sel_spl.size() == 1 && group_sel_obj.empty()) {
            selected_spline = group_sel_spl.front();
            group_sel_spl.clear();
            group_sel_spl_ids.clear();
            show_spline_at(static_cast<std::size_t>(selected_spline));
        } else {
            panel.clear_selection_props();
        }
        for (auto id : oids) etm.track_o.insert(id);
        for (auto id : sids) etm.track_s.insert(id);
    };
    auto et_first = [&](const std::vector<std::int32_t>& v, std::size_t n, const std::filesystem::path& not_using = {}) {
        std::vector<std::int32_t> r;
        for (auto id : v) {
            if (r.size() >= n) break;
            if (!not_using.empty()) {
                const bool uses = &v == &etm.spls
                                      ? std::any_of(edit_splines.begin(), edit_splines.end(), [&](const auto& s) { return s.id == id && s.sli_path == not_using; })
                                      : std::any_of(edit_objects.begin(), edit_objects.end(), [&](const auto& o) { return o.id == id && o.sco_path == not_using; });
                if (uses) continue;
            }
            // (in its own list: an object and a spline may share a number)
            const bool alive = &v == &etm.spls
                                   ? std::any_of(edit_splines.begin(), edit_splines.end(), [&](const auto& s) { return s.id == id; })
                                   : std::any_of(edit_objects.begin(), edit_objects.end(), [&](const auto& o) { return o.id == id; });
            if (alive) r.push_back(id);
        }
        return r;
    };
    // an action: the selection, then its panel event or keys. Returns false when it cannot run (nothing to act on)
    struct EtAction {
        std::string name;
        std::function<bool()> start;
    };
    auto et_group_ev = [&](std::function<void(ui::EditorSidePanelState&)> f) {
        etm.ev_fn = std::move(f);
        etm.ev_frame = etm.frame;
        return true;
    };
    auto et_actions = [&](std::size_t n) {
        std::vector<EtAction> a;
        const std::string ns = std::to_string(n);
        const bool objs_ok = etm.objs.size() >= n, spls_ok = etm.spls.size() >= n;
        if (objs_ok) {
        a.push_back({"mover_" + ns, [&, n]() {
                         const auto o = et_first(etm.objs, n);
                         if (o.size() < n) return false;
                         et_select(o, {});
                         return et_group_ev([](ui::EditorSidePanelState& e) {
                             e.group_apply_delta = e.group_new_gesture = true;
                             e.group_delta[0] = 2.5f, e.group_delta[1] = -1.5f;
                         });
                     }});
        a.push_back({"girar_" + ns, [&, n]() {
                         const auto o = et_first(etm.objs, n);
                         if (o.size() < n) return false;
                         et_select(o, {});
                         return et_group_ev([](ui::EditorSidePanelState& e) {
                             e.group_apply_delta = e.group_new_gesture = true;
                             e.group_about_center = true;
                             e.group_delta[3] = 17.f;
                         });
                     }});
        a.push_back({"altura_" + ns, [&, n]() {
                         const auto o = et_first(etm.objs, n);
                         if (o.size() < n) return false;
                         et_select(o, {});
                         float z = 0.f;
                         for (const auto& ob : edit_objects)
                             if (std::find(o.begin(), o.end(), ob.id) != o.end()) z += ob.position.z;
                         z = z / static_cast<float>(o.size()) + 1.25f;
                         return et_group_ev([z](ui::EditorSidePanelState& e) {
                             e.group_set_z = true;
                             e.group_about_center = true;
                             e.group_z = z;
                         });
                     }});
        a.push_back({"lista_" + ns, [&, n]() {
                         const auto o = et_first(etm.objs, n);
                         if (o.size() < n) return false;
                         et_select(o, {});
                         std::vector<ui::EditorSidePanelState::GroupRow> rows;
                         for (const auto& ob : edit_objects) {
                             if (std::find(o.begin(), o.end(), ob.id) == o.end()) continue;
                             ui::EditorSidePanelState::GroupRow r{};
                             r.id = ob.id;
                             r.v[0] = ob.position.x + 1.f, r.v[1] = ob.position.y, r.v[2] = ob.position.z;
                             r.v[3] = ob.rotation_deg.y, r.v[4] = ob.rotation_deg.x + 5.f, r.v[5] = ob.rotation_deg.z;
                             r.v[6] = ob.align_terrain ? 1.f : 0.f;
                             rows.push_back(r);
                         }
                         return et_group_ev([rows](ui::EditorSidePanelState& e) {
                             e.group_list_apply = true;
                             e.group_rows = rows;
                         });
                     }});
        a.push_back({"reemplazar_" + ns, [&, n]() {
                         if (etm.other_sco.empty()) return false;
                         const auto o = et_first(etm.objs, n, etm.other_sco);
                         if (o.size() < n) return false;
                         et_select(o, {});
                         const auto np = etm.other_sco;
                         return et_group_ev([np](ui::EditorSidePanelState& e) {
                             e.replace_sel_apply = true;
                             e.replace_sel_spline = false;
                             e.replace_sel_path = np;
                         });
                     }});
        a.push_back({"borrar_" + ns, [&, n]() {
                         const auto o = et_first(etm.objs, n);
                         if (o.size() < n) return false;
                         et_select(o, {});
                         ui::ui_auto_push("vk del");
                         return true;
                     }});
        a.push_back({"copiar_pegar_" + ns, [&, n]() {
                         const auto o = et_first(etm.objs, n);
                         if (o.size() < n) return false;
                         et_select(o, {});
                         // Ctrl+C, Ctrl+V and a click on the 3D view to set the copy down (40 % right of the panel)
                         const ImGuiViewport* vp = ImGui::GetMainViewport();
                         const int cx = static_cast<int>(vp->Pos.x + vp->Size.x * 0.62f), cy = static_cast<int>(vp->Pos.y + vp->Size.y * 0.45f);
                         ui::ui_auto_push("move " + std::to_string(cx) + " " + std::to_string(cy));
                         ui::ui_auto_push("vk ctrl+c");
                         ui::ui_auto_push("vk ctrl+v");
                         ui::ui_auto_push("move " + std::to_string(cx + 40) + " " + std::to_string(cy + 20));
                         ui::ui_auto_push("click " + std::to_string(cx + 40) + " " + std::to_string(cy + 20));
                         return true;
                     }});
        }
        if (spls_ok) {
        a.push_back({"mover_spl_" + ns, [&, n]() {
                         const auto s = et_first(etm.spls, n);
                         if (s.size() < n) return false;
                         et_select({}, s);
                         return et_group_ev([](ui::EditorSidePanelState& e) {
                             e.group_apply_delta = e.group_new_gesture = true;
                             e.group_delta[0] = -3.f, e.group_delta[1] = 2.f, e.group_delta[3] = 4.f;
                         });
                     }});
        a.push_back({"alinear_spl_" + ns, [&, n]() {
                         const auto s = et_first(etm.spls, (std::max)(n, std::size_t{2}));
                         if (s.size() < 2) return false;
                         et_select({}, s);
                         int want = 3;
                         for (const auto& sp : edit_splines)
                             if (sp.id == s.front()) want = sp.terrain_align == 3 ? 1 : 3;
                         return et_group_ev([want](ui::EditorSidePanelState& e) {
                             e.group_spline_align = true;
                             e.group_spline_align_value = want;
                         });
                     }});
        }
        if (n <= 10 && spls_ok) {
            a.push_back({"reemplazar_spl_" + ns, [&, n]() {
                             if (etm.other_sli.empty()) return false;
                             const auto s = et_first(etm.spls, n, etm.other_sli);
                             if (s.size() < n) return false;
                             et_select({}, s);
                             const auto np = etm.other_sli;
                             return et_group_ev([np](ui::EditorSidePanelState& e) {
                                 e.replace_sel_apply = true;
                                 e.replace_sel_spline = true;
                                 e.replace_sel_path = np;
                             });
                         }});
            a.push_back({"borrar_spl_" + ns, [&, n]() {
                             const auto s = et_first(etm.spls, n);
                             if (s.size() < n) return false;
                             et_select({}, s);
                             ui::ui_auto_push("vk del");
                             return true;
                         }});
        }
        if (n == 1 && spls_ok)
            a.push_back({"partir_spl_1", [&, n]() {
                             const auto s = et_first(etm.spls, 1);
                             if (s.empty()) return false;
                             et_select({}, s);
                             return et_group_ev([](ui::EditorSidePanelState& e) {
                                 e.spline_split = true;
                                 e.spline_split_cuts = 1;
                             });
                         }});
        return a;
    };
    // A point of the 3D view that no window covers (the k-th one found, scanning from the middle out): a click there
    // reaches the map. (The catalog clicks at fixed spots landed on a window three times out of five.)
    auto et_free_spot = [&](int k) -> std::pair<int, int> {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        auto covered = [&](float x, float y) {
            for (ImGuiWindow* w : GImGui->Windows) {
                if (!w->WasActive || w->Hidden) continue;
                if (w->Size.x * w->Size.y > 0.8f * vp->Size.x * vp->Size.y) continue; // (the dock host behind everything)
                if (x >= w->Pos.x - 8 && x <= w->Pos.x + w->Size.x + 8 && y >= w->Pos.y - 8 && y <= w->Pos.y + w->Size.y + 8)
                    return true;
            }
            return false;
        };
        int found = 0;
        for (float fy : {0.55f, 0.45f, 0.65f, 0.35f, 0.75f})
            for (float fx : {0.50f, 0.58f, 0.42f, 0.66f, 0.34f, 0.74f, 0.26f, 0.82f}) {
                const float x = vp->Pos.x + vp->Size.x * fx, y = vp->Pos.y + vp->Size.y * fy;
                if (!covered(x, y) && !covered(x + 30, y - 40) && found++ == k) return {static_cast<int>(x), static_cast<int>(y)};
            }
        return {static_cast<int>(vp->Pos.x + vp->Size.x * 0.5f), static_cast<int>(vp->Pos.y + vp->Size.y * 0.55f)};
    };
    // ---- the step machine ----
    auto et_push = [&](std::function<bool()> f) { etm.q.push_back(std::move(f)); };
    auto et_wait_settled = [&](const std::string& what) {
        et_push([&, what]() {
            // A paste waits for a click on the 3D view; the first one may land on a window that opened since (the
            // selection list, a toast): another spot, up to four, before calling it a failure.
            if (marquee.phase == MarqueePhase::Placing && ui::ui_auto_idle() && ++etm.place_wait > 30) {
                etm.place_wait = 0;
                static constexpr float kSpots[4][2] = {{0.55f, 0.70f}, {0.75f, 0.30f}, {0.48f, 0.35f}, {0.70f, 0.62f}};
                if (etm.place_tries < 4) {
                    const ImGuiViewport* vp = ImGui::GetMainViewport();
                    const int x = static_cast<int>(vp->Pos.x + vp->Size.x * kSpots[etm.place_tries][0]);
                    const int y = static_cast<int>(vp->Pos.y + vp->Size.y * kSpots[etm.place_tries][1]);
                    ++etm.place_tries;
                    ui::ui_auto_push("move " + std::to_string(x) + " " + std::to_string(y));
                    ui::ui_auto_push("click " + std::to_string(x) + " " + std::to_string(y));
                } else {
                    et_say(what, false, "lo pegado no se pudo soltar con un clic en 5 lugares");
                    ui::ui_auto_push("vk esc");
                    etm.place_tries = 0;
                }
            }
            if (marquee.phase != MarqueePhase::Placing) etm.place_tries = 0;
            if (!et_settled()) {
                if (++etm.settle_frames > 1800) {
                    std::string why;
                    if (async_remesh_backlog()) why += "mallas en cola ";
                    if (!undo_remesh_queue.empty()) why += "mallas del deshacer ";
                    if (group_settle_busy()) why += "asentando grupo ";
                    if (stream_busy()) why += "cargando teselas ";
                    if (sa_pause_lists) why += "listas en el hilo de carga ";
                    if (edit_mode != EditMode::None) why += "modo " + std::to_string(static_cast<int>(edit_mode)) + " ";
                    if (marquee.phase != MarqueePhase::None) why += "recuadro/pegado sin soltar ";
                    if (!ui::ui_auto_idle()) why += "pasos del guion ";
                    if (etm.ev_fn) why += "pedido del panel ";
                    if (history_step_wanted) why += "deshacer pedido ";
                    if (save_job_active) why += "guardando ";
                    et_say(what, false, "no se asento en 1800 cuadros: " + why);
                    if (edit_mode != EditMode::None || marquee.phase != MarqueePhase::None) ui::ui_auto_push("vk esc");
                    etm.settle_frames = 0;
                    return true;
                }
                return false;
            }
            if (++etm.wait_frames < 4) return false; // (and a few frames more: what it starts comes in late)
            etm.wait_frames = 0;
            etm.settle_frames = 0;
            return true;
        });
    };
    auto et_history = [&](bool redo, int n) {
        for (int i = 0; i < n; ++i) {
            et_push([&, redo]() {
                history_step_wanted = redo ? 1 : -1;
                return true;
            });
            et_wait_settled(redo ? "rehacer" : "deshacer");
        }
    };
    // one action, checked: does something, undo = before, redo = after, `reps` times
    auto et_check_action = [&](const EtAction& act, int reps) {
        for (int r = 0; r < reps; ++r) {
            const std::string tag = act.name + (reps > 1 ? " #" + std::to_string(r + 1) : "");
            et_push([&, act, tag, r]() {
                if (r == 0) etm.files_act = et_files(); // (once per action: an edit must not write the map before a save)
                etm.undo0 = undo_stack.size();
                etm.cur = tag;
                etm.t0 = glfwGetTime();
                // (start() selects and asks: the panel event runs later this frame, the keys in the next ones - the
                //  print taken now is the map with the selection the step will hold)
                if (!act.start()) {
                    et_say(tag, false, "no se pudo empezar (faltan elementos)");
                    etm.cur.clear();
                }
                etm.before = et_fp();
                return true;
            });
            et_wait_settled(tag);
            et_push([&, tag, r]() {
                if (etm.cur.empty()) return true;
                if (r == 0) {
                    const auto fd = et_files_diff(etm.files_act, et_files());
                    if (!fd.empty()) et_say(tag + " archivos", false, "escribio el mapa en disco sin guardar (no lo deshace): " + fd);
                }
                const double ms = (glfwGetTime() - etm.t0) * 1000.0;
                etm.after = et_fp();
                const std::string d = et_diff(etm.before, etm.after, false);
                if (d.empty()) et_say(tag, false, "la accion no cambio nada");
                else if (undo_stack.size() <= etm.undo0 && etm.undo0 < kMaxUndo) et_say(tag, false, "cambio el mapa sin paso de deshacer: " + d);
                else log::info("edit_test mapa " + tag + " hecho en " + et_fmt("%.0f", ms) + " ms: " + d);
                return true;
            });
            et_history(false, 1);
            et_push([&, tag]() {
                if (etm.cur.empty()) return true;
                const std::string d = et_diff(etm.before, et_fp(), true);
                et_say(tag + " deshacer", d.empty(), d.empty() ? "" : "no volvio a como estaba: " + d);
                return true;
            });
            et_history(true, 1);
            et_push([&, tag]() {
                if (etm.cur.empty()) return true;
                const std::string d = et_diff(etm.after, et_fp(), true);
                et_say(tag + " rehacer", d.empty(), d.empty() ? "" : "no volvio a quedar hecho: " + d);
                return true;
            });
            et_history(false, 1); // (back to the start for the next one)
            et_push([&, tag]() {
                if (etm.cur.empty()) return true;
                const std::string d = et_diff(etm.before, et_fp(), true);
                if (!d.empty()) et_say(tag + " deshacer de nuevo", false, d);
                etm.cur.clear();
                return true;
            });
        }
    };
    auto et_stack_bytes = [&]() { return undo_bytes_total(); }; // (the same count the stack trims by)
    auto et_plan = [&]() {
        // 1) each action alone, 10 times, with 1 and 10 elements; the others with 200 / 2000 once (ms and memory)
        // 0) a save with no edit first: the base the save after undoing has to match (the first save may write the map in
        //    its own way - what goes to which tile, number format - with nothing edited; logged, not counted as a failure)
        et_push([&]() {
            ui::ui_auto_push("vk ctrl+s");
            return true;
        });
        et_wait_settled("guardar_sin_editar");
        et_push([&]() {
            etm.raw_saved0 = et_files_raw();
            const auto d = et_lines_diff(etm.raw0, etm.raw_saved0, "guardar_sin_editar");
            log::info("edit_test mapa guardar sin editar: " + (d.empty() ? std::string("igual al mapa de origen") : "cambia contra el origen: " + d));
            etm.files0 = et_files();
            return true;
        });
        for (std::size_t n : {std::size_t{1}, std::size_t{10}})
            for (const auto& act : et_actions(n)) et_check_action(act, 10);
        // the files right after all of that was undone: as at the start
        et_push([&]() {
            ui::ui_auto_push("vk ctrl+s");
            return true;
        });
        et_wait_settled("guardar");
        et_push([&]() {
            const auto now_raw = et_files_raw();
            const auto d = et_files_close(etm.raw_saved0, now_raw);
            if (!d.empty()) et_lines_diff(etm.raw_saved0, now_raw, "guardar_tras_deshacer"); // (the files, to read)
            et_say("guardar_tras_deshacer", d.empty(), d.empty() ? "" : "distinto de guardar sin editar: " + d);
            return true;
        });
        for (std::size_t n : {std::size_t{200}, std::size_t{2000}})
            for (const auto& act : et_actions(n)) {
                if (act.name.rfind("reemplazar_spl", 0) == 0 || act.name.rfind("borrar_spl", 0) == 0) continue;
                et_check_action(act, 1);
                et_push([&, act]() {
                    log::info("edit_test mapa " + act.name + " pila: " + std::to_string(undo_stack.size()) + " pasos " +
                              et_fmt("%.1f", static_cast<double>(et_stack_bytes()) / 1048576.0) + " MB");
                    return true;
                });
            }
        // 1b) The catalog: a .sli chosen, several streets placed with N + click, another .sli chosen and more placed; each
        //     takes the choice of its moment, the ones before keep theirs; with one street selected a new choice replaces
        //     only it, in one step; undo all of it = as before. (The choice now reaches the editor only when it is made.)
        const auto cat_pick = [&](const std::filesystem::path* which) {
            et_push([&, which]() {
                panel.remember_catalog_path(*which); // (the catalog list shows it selected, as a click there does)
                const int sel = panel.catalog_spline_sel();
                return et_group_ev([sel](ui::EditorSidePanelState& e) { e.select_catalog_spline = sel; });
            });
            et_wait_settled("catalogo elegir");
        };
        const auto cat_place = [&](int k, const std::filesystem::path* want) {
            et_push([&, k]() {
                et_select({}, {}); // (nothing selected: N starts a new street from the catalog choice)
                const auto [x, y] = et_free_spot(k);
                ui::ui_auto_push("move " + std::to_string(x) + " " + std::to_string(y));
                ui::ui_auto_push("vk n");
                ui::ui_auto_push("move " + std::to_string(x + 30) + " " + std::to_string(y - 40));
                ui::ui_auto_push("click " + std::to_string(x + 30) + " " + std::to_string(y - 40));
                etm.undo0 = undo_stack.size();
                etm.before = et_fp();
                return true;
            });
            et_wait_settled("catalogo colocar");
            et_push([&, k, want]() {
                const auto now = et_fp();
                std::int32_t nid = 0;
                for (const auto& [id, v] : now.s)
                    if (!etm.before.s.count(id)) nid = id;
                if (nid == 0) {
                    et_say("catalogo colocar " + std::to_string(k + 1), false, "N + clic no puso ninguna calle");
                    return true;
                }
                etm.track_s.insert(nid);
                etm.cat_placed.emplace_back(nid, *want);
                std::string bad;
                for (const auto& [id, w] : etm.cat_placed)
                    for (const auto& x : edit_splines)
                        if (x.id == id && x.sli_path.filename() != w.filename())
                            bad += " id=" + std::to_string(id) + " tiene " + omsi::path_utf8(x.sli_path.filename()) + " y debia " + omsi::path_utf8(w.filename());
                et_select({}, {}); // (N leaves the new street selected: the next catalog pick would rightly replace it)
                et_say("catalogo colocar " + std::to_string(k + 1), bad.empty() && undo_stack.size() == etm.undo0 + 1,
                       !bad.empty() ? "otra .sli:" + bad
                                    : (undo_stack.size() == etm.undo0 + 1 ? "" : std::to_string(undo_stack.size() - etm.undo0) + " pasos de deshacer"));
                return true;
            });
        };
        et_push([&]() {
            // A: the replacement .sli; B: the most used one that is not A
            etm.cat_a = etm.other_sli;
            std::map<std::filesystem::path, int> n;
            for (const auto& x : edit_splines)
                if (x.sli_path != etm.cat_a) ++n[x.sli_path];
            for (const auto& [pth, c] : n)
                if (etm.cat_b.empty() || c > n[etm.cat_b]) etm.cat_b = pth;
            etm.cat_placed.clear();
            et_select({}, {});
            panel.set_tool(ui::EditorTool::Spline); panel.queue_imgui_tool_tab(static_cast<int>(ui::EditorTool::Spline)); // (as Tab does: the panel's tab sets the tool every frame)
            etm.cat_undo0 = undo_stack.size();
            etm.cat_before = et_fp();
            return true;
        });
        et_wait_settled("catalogo");
        cat_pick(&etm.cat_a);
        for (int k = 0; k < 3; ++k) cat_place(k, &etm.cat_a);
        cat_pick(&etm.cat_b);
        for (int k = 3; k < 5; ++k) cat_place(k, &etm.cat_b);
        // one placed street selected: a new choice replaces only it, in one step
        et_push([&]() {
            if (etm.cat_placed.size() < 2) return true;
            et_select({}, {etm.cat_placed.front().first});
            etm.undo0 = undo_stack.size();
            etm.before = et_fp();
            return true;
        });
        et_wait_settled("catalogo con seleccion");
        et_push([&]() { // (choosing the .sli it already has changes nothing, rightly: choose the other one)
            if (!etm.cat_placed.empty()) etm.cat_c = etm.cat_placed.front().second == etm.cat_b ? etm.cat_a : etm.cat_b;
            return true;
        });
        cat_pick(&etm.cat_c);
        et_push([&]() {
            if (etm.cat_placed.size() < 2) return true;
            etm.cat_placed.front().second = etm.cat_c; // (the selected one takes the new choice, the rest keep theirs)
            std::string bad;
            for (const auto& [id, w] : etm.cat_placed)
                for (const auto& x : edit_splines)
                    if (x.id == id && x.sli_path.filename() != w.filename())
                        bad += " id=" + std::to_string(id) + " tiene " + omsi::path_utf8(x.sli_path.filename()) + " y debia " + omsi::path_utf8(w.filename());
            const std::size_t steps = undo_stack.size() - etm.undo0;
            et_say("catalogo cambiar con seleccion", bad.empty() && steps == 1,
                   !bad.empty() ? "otra .sli:" + bad : (steps == 1 ? "" : std::to_string(steps) + " pasos de deshacer (debia 1)"));
            return true;
        });
        // undo all of it: as before (and the tool back to objects for what follows)
        et_push([&]() {
            // one undo a frame until back at the step count of the start of the case
            if (undo_stack.size() > etm.cat_undo0) {
                if (history_step_wanted == 0 && et_settled()) history_step_wanted = -1;
                if (++etm.settle_frames > 3000) {
                    et_say("catalogo deshacer", false, "no llego al principio: quedan " + std::to_string(undo_stack.size() - etm.cat_undo0) + " pasos");
                    etm.settle_frames = 0;
                    return true;
                }
                return false;
            }
            etm.settle_frames = 0;
            return true;
        });
        et_wait_settled("catalogo deshacer");
        et_push([&]() {
            const auto d = et_diff(etm.cat_before, et_fp(), true);
            et_say("catalogo deshacer todo", d.empty(), d);
            panel.set_tool(ui::EditorTool::Object); panel.queue_imgui_tool_tab(static_cast<int>(ui::EditorTool::Object)); // (as Tab does: the panel's tab sets the tool every frame)
            return true;
        });
        // 2) Ctrl+Z / Ctrl+Y from the keyboard, one right after the other
        et_push([&]() {
            const bool ok = et_actions(10)[0].start();
            etm.before = et_fp();
            return ok || true;
        });
        et_wait_settled("teclado");
        et_push([&]() {
            etm.after = et_fp();
            ui::ui_auto_push("vk ctrl+z");
            ui::ui_auto_push("vk ctrl+y");
            ui::ui_auto_push("vk ctrl+z");
            return true;
        });
        et_wait_settled("ctrl_z_ctrl_y");
        et_push([&]() {
            const auto d = et_diff(etm.before, et_fp(), true);
            et_say("ctrl_z_ctrl_y_ctrl_z", d.empty(), d);
            return true;
        });
        // 3) undo in the middle of a drag: G on one object, the pointer moves, Ctrl+Z, Esc: as before
        et_push([&]() {
            const auto o = et_first(etm.objs, 1);
            if (o.empty()) return true;
            et_select(o, {});
            etm.before = et_fp();
            etm.undo0 = undo_stack.size();
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            const int cx = static_cast<int>(vp->Pos.x + vp->Size.x * 0.62f), cy = static_cast<int>(vp->Pos.y + vp->Size.y * 0.45f);
            ui::ui_auto_push("move " + std::to_string(cx) + " " + std::to_string(cy));
            ui::ui_auto_push("vk g");
            ui::ui_auto_push("move " + std::to_string(cx + 120) + " " + std::to_string(cy + 60));
            ui::ui_auto_push("vk ctrl+z");
            ui::ui_auto_push("move " + std::to_string(cx + 200) + " " + std::to_string(cy + 90));
            ui::ui_auto_push("vk esc");
            return true;
        });
        et_wait_settled("deshacer_en_arrastre");
        et_push([&]() {
            const auto d = et_diff(etm.before, et_fp(), true);
            et_say("deshacer_en_arrastre", d.empty() && undo_stack.size() == etm.undo0,
                   d.empty() ? (undo_stack.size() == etm.undo0 ? "" : "la pila quedo con " + std::to_string(undo_stack.size()) + " pasos (antes " + std::to_string(etm.undo0) + ")") : d);
            return true;
        });
        // 4) a random batch of 200 actions by seed, then undo ALL (+20), redo ALL (+20), half back and a new one
        et_push([&]() {
            etm.rng.seed(etm.seed);
            etm.chain.clear();
            etm.chain_known.clear();
            etm.chain_names.clear();
            etm.chain.push_back(et_fp());
            etm.chain_known.push_back(1);
            etm.chain_names.push_back("inicio");
            log::info("edit_test mapa tanda semilla " + std::to_string(etm.seed));
            return true;
        });
        for (int i = 0; i < 200; ++i) {
            et_push([&, i]() {
                const auto acts = et_actions(10);
                etm.undo0 = undo_stack.size();
                for (int tries = 0; tries < 8; ++tries) {
                    const auto& a = acts[std::uniform_int_distribution<std::size_t>(0, acts.size() - 1)(etm.rng)];
                    if (a.start()) {
                        etm.cur = a.name;
                        return true;
                    }
                }
                etm.cur.clear();
                et_say("tanda paso " + std::to_string(i), false, "ninguna accion pudo empezar");
                return true;
            });
            et_wait_settled("tanda");
            et_push([&, i]() {
                // The chain holds one state per undo step: an action that changed nothing (a paste cancelled after
                // a timeout) adds none; one that left two steps adds a state the test never saw.
                const auto now = et_fp();
                // a street of the test, in the data and inside the visual radius, has to be drawn
                for (const auto& [sid, n] : now.drs) {
                    if (n != 0 || etm.undrawn_seen.count(sid)) continue;
                    for (const auto& x : edit_splines)
                        if (x.id == sid && visual_in_radius_spline(x)) {
                            etm.undrawn_seen.insert(sid);
                            std::error_code ec2;
                            if (!std::filesystem::exists(x.sli_path, ec2)) { // (the map's data: nothing can draw it)
                                log::info("edit_test mapa: calle id=" + std::to_string(sid) + " sin malla porque falta " +
                                          omsi::path_utf8(x.sli_path.filename()) + " en disco (dato del mapa)");
                                continue;
                            }
                            et_say("tanda paso " + std::to_string(i + 1) + " " + etm.cur, false,
                                   "calle id=" + std::to_string(sid) + " en los datos y dentro del radio, sin malla");
                        }
                }
                const std::size_t steps = undo_stack.size() > etm.undo0 ? undo_stack.size() - etm.undo0 : 0;
                const bool changed = !et_diff(etm.chain.back(), now, true).empty();
                const std::string tag = "tanda paso " + std::to_string(i + 1) + " " + etm.cur;
                if (!changed && steps == 0) return true;
                if (!changed) {
                    et_say(tag, false, "paso de deshacer que no cambia nada (borra los pasos para rehacer)");
                } else if (steps == 0 && etm.undo0 < kMaxUndo) {
                    et_say(tag, false, "cambio el mapa sin paso de deshacer");
                    etm.chain.back() = now; // (no step to go back through: the last state is this one)
                    return true;
                } else if (steps > 1) {
                    et_say(tag, false, std::to_string(steps) + " pasos de deshacer para una accion");
                }
                for (std::size_t k = 1; k < steps; ++k) {
                    etm.chain.push_back(now);
                    etm.chain_known.push_back(0);
                    etm.chain_names.push_back(etm.cur + " (paso extra)");
                }
                etm.chain.push_back(now);
                etm.chain_known.push_back(1);
                etm.chain_names.push_back(etm.cur);
                return true;
            });
        }
        et_push([&]() {
            log::info("edit_test mapa tanda: pila " + std::to_string(undo_stack.size()) + " pasos " +
                      et_fmt("%.1f", static_cast<double>(et_stack_bytes()) / 1048576.0) + " MB");
            return true;
        });
        // undo everything, one by one: each step must be the state of the step before
        et_push([&]() {
            etm.undone = 0;
            etm.capped = false;
            return true;
        });
        for (int i = 0; i < 220; ++i) {
            et_history(false, 1);
            et_push([&, i]() {
                const auto now = et_fp();
                const int top = static_cast<int>(etm.chain.size()) - 1; // chain[top] = after the last action
                const int here = top - etm.undone;                      // where the map is supposed to be before this undo
                if (etm.capped || here <= 0) {
                    // nothing left to undo: it must not change anything
                    const auto d = et_diff(etm.chain[static_cast<std::size_t>((std::max)(here, 0))], now, true);
                    if (!d.empty()) et_say("deshacer_de_mas " + std::to_string(i + 1), false, d);
                    return true;
                }
                if (!etm.chain_known[static_cast<std::size_t>(here - 1)]) {
                    ++etm.undone; // (a state the test never saw)
                    return true;
                }
                const auto d = et_diff(etm.chain[static_cast<std::size_t>(here - 1)], now, true);
                if (d.empty()) {
                    ++etm.undone;
                    return true;
                }
                if (et_diff(etm.chain[static_cast<std::size_t>(here)], now, true).empty() && undo_stack.empty() &&
                    redo_stack.size() == static_cast<std::size_t>(etm.undone)) {
                    etm.capped = true; // the stack ran out: undo does nothing any more
                    et_say("deshacer_todo", false, "solo " + std::to_string(etm.undone) + " de " + std::to_string(top) +
                                                       " pasos: la pila se vacio antes (guarda " + std::to_string(kMaxUndo) + ")");
                } else if (et_diff(etm.chain[static_cast<std::size_t>(here)], now, true).empty()) {
                    et_say("deshacer_todo paso " + std::to_string(etm.undone + 1), false, "el deshacer no cambio nada (quedan " +
                                                                                              std::to_string(undo_stack.size()) + " pasos)");
                    ++etm.undone;
                } else {
                    std::string more;
                    if (d.rfind("mallas de la spline id=", 0) == 0) {
                        // what the spline is now: in the data, its mesh alive, chunks, inside the visual radius
                        const std::int32_t sid = std::atoi(d.c_str() + 23);
                        const map::SplineInst* sp = nullptr;
                        for (const auto& x : edit_splines)
                            if (x.id == sid) sp = &x;
                        const auto* g = find_spline_gpu(sid);
                        more = std::string(" [") + (sp ? "en datos" : "no esta en datos") + ", malla " +
                               (g ? (g->alive ? "viva" : "muerta") : "nunca") + " " + std::to_string(g ? g->chunks.size() : 0) +
                               " trozos" + (sp ? (visual_in_radius_spline(*sp) ? ", dentro del radio" : ", fuera del radio") : "") +
                               ", paso: " + (etm.undone < static_cast<int>(etm.chain_names.size()) ? etm.chain_names[etm.chain_names.size() - 1 - static_cast<std::size_t>(etm.undone)] : std::string("?")) + "]";
                    }
                    et_say("deshacer_todo paso " + std::to_string(etm.undone + 1), false, d + more);
                    ++etm.undone;
                }
                return true;
            });
        }
        et_push([&]() {
            if (!etm.capped && etm.undone + 1 >= static_cast<int>(etm.chain.size())) et_say("deshacer_todo", true, std::to_string(etm.undone) + " pasos");
            return true;
        });
        et_push([&]() {
            etm.before = et_fp(); // the bottom of the stack
            return true;
        });
        et_history(true, 230);
        et_push([&]() {
            const auto d = et_diff(etm.chain.back(), et_fp(), true);
            et_say("rehacer_todo_y_de_mas", d.empty(), d);
            return true;
        });
        et_history(false, 10);
        et_push([&]() {
            (void)et_actions(10)[0].start(); // a new action: the redo branch has to go
            etm.before = et_fp();
            return true;
        });
        et_wait_settled("rama_nueva");
        et_push([&]() {
            et_say("rama_nueva", redo_stack.empty(), redo_stack.empty() ? "" : "quedaron " + std::to_string(redo_stack.size()) + " pasos para rehacer");
            etm.after = et_fp();
            return true;
        });
        et_history(true, 3);
        et_push([&]() {
            const auto d = et_diff(etm.after, et_fp(), true);
            et_say("rama_nueva rehacer vacio", d.empty(), d);
            return true;
        });
        // 5) a last edit, saved, with its print for FEDITOR_EDIT_TEST=mapa_verifica (load again and compare)
        et_push([&]() {
            (void)et_actions(10)[0].start();
            return true;
        });
        et_wait_settled("ultima");
        et_push([&]() {
            ui::ui_auto_push("vk ctrl+s");
            return true;
        });
        et_wait_settled("guardar_final");
        et_push([&]() {
            std::ofstream f(etm.out_dir / "huella_guardada.txt", std::ios::binary);
            const auto fp = et_fp();
            for (const auto& [k, v] : fp.o) f << "o " << k << " " << v << "\n";
            for (const auto& [k, v] : fp.s) f << "s " << k << " " << v << "\n";
            for (const auto& [k, v] : fp.a) f << "a " << k << " " << v << "\n";
            et_say("guardar_final", static_cast<bool>(f), "");
            return true;
        });
    };
    auto edit_test_mapa_inject = [&](ui::EditorSidePanelState& e) {
        // (a frame after the selection, as a user's click and the panel button never fall in the same frame: the
        //  panel's catalog follows a shown spline one frame later)
        if (etm.mode <= 0 || !etm.ev_fn || etm.frame <= etm.ev_frame) return;
        etm.ev_fn(e);
        etm.ev_fn = nullptr;
    };
    auto edit_test_mapa_tick = [&]() {
        if (etm.mode == 0) return;
        if (etm.mode < 0) {
            const char* e = std::getenv("FEDITOR_EDIT_TEST");
            const std::string w = e ? e : "";
            etm.mode = w == "mapa" ? 1 : (w == "mapa_verifica" ? 2 : 0);
            if (const char* s = std::getenv("FEDITOR_EDIT_SEED"); s && *s) etm.seed = static_cast<std::uint32_t>(std::strtoul(s, nullptr, 10));
            etm.out_dir = std::filesystem::path(L"F:/feditor_tmp/137/mapa");
            if (const char* d = std::getenv("FEDITOR_EDIT_OUT"); d && *d) etm.out_dir = std::filesystem::u8path(d);
            if (etm.mode == 0) return;
        }
        if (etm.finished) return;
        ++etm.frame;
        if (!etm.started) {
            if (etm.frame < 600 || edit_splines.empty() || stream_busy() || sa_pause_lists) return;
            etm.started = true;
            if (view_only) {
                et_say("inicio", false, "el editor esta en solo visualizar: no se puede editar");
                etm.finished = true;
                return;
            }
            float cx = camera.target_x, cy = camera.target_y;
            if (etm.mode == 2) {
                // load again: the print the test left must be what the map has now
                std::ifstream f(etm.out_dir / "huella_guardada.txt", std::ios::binary);
                std::map<std::int32_t, std::string> o, s;
                std::string kind, line;
                while (f >> kind) {
                    std::int32_t id = 0;
                    f >> id;
                    std::getline(f, line);
                    if (!line.empty() && line.front() == ' ') line.erase(0, 1);
                    if (kind == "o") o[id] = line;
                    else if (kind == "s") s[id] = line;
                }
                EtFp a, b = et_fp();
                a.o = std::move(o);
                a.s = std::move(s);
                b.a.clear();
                b.sa.clear();
                a.grp = b.grp, a.del = b.del;
                // (the .map holds 3 decimals: a value comes back within the last digit written)
                auto near_num = [](const std::string& x, const std::string& y) {
                    if (x == y) return true;
                    std::istringstream sa(x), sb(y);
                    std::string ta, tb;
                    while (sa >> ta && sb >> tb) {
                        if (ta == tb) continue;
                        const auto ea = ta.find('='), eb = tb.find('=');
                        if (ea == std::string::npos || ta.compare(0, ea, tb, 0, eb) != 0) return false;
                        char* pa = nullptr;
                        char* pb = nullptr;
                        const double va = std::strtod(ta.c_str() + ea + 1, &pa), vb = std::strtod(tb.c_str() + eb + 1, &pb);
                        if (*pa || *pb) return false;
                        const auto dot = ta.find('.', ea);
                        const int dec = dot == std::string::npos ? 0 : static_cast<int>(ta.size() - dot - 1);
                        if (std::fabs(va - vb) > (std::max)(1.01 * std::pow(10.0, -dec), 2.5e-7 * (std::max)(std::fabs(va), std::fabs(vb)))) return false; // (or a float's own step: ~0.002 at 19500)
                    }
                    return true;
                };
                for (auto& [k, v] : a.o)
                    if (const auto it = b.o.find(k); it != b.o.end() && near_num(v, it->second)) v = it->second;
                for (auto& [k, v] : a.s)
                    if (const auto it = b.s.find(k); it != b.s.end() && near_num(v, it->second)) v = it->second;
                const auto d = et_diff(a, b, false);
                et_say("volver_a_cargar", !a.o.empty() && d.empty(), a.o.empty() ? "no hay huella guardada" : d);
                log::info("edit_test mapa DONE ok=" + std::to_string(etm.ok) + " fail=" + std::to_string(etm.fail));
                etm.finished = true;
                return;
            }
            // the working set: plain objects and splines nearest to the camera (no attachments, no entrypoints)
            std::vector<std::pair<float, std::int32_t>> od, sd;
            std::map<std::filesystem::path, int> sco_n, sli_n;
            for (const auto& o : edit_objects) {
                if (spline_attach_spawn_ids.count(o.id) || find_attach_for_child(o.id)) continue;
                const sco::SceneryObject* so = cached_sco(o.sco_path);
                if (!so || so->special == sco::ScoSpecial::EntryPoint) continue;
                od.push_back({std::hypot(o.position.x - cx, o.position.y - cy), o.id});
                ++sco_n[o.sco_path];
            }
            for (const auto& s : edit_splines) {
                sd.push_back({std::hypot(s.position.x - cx, s.position.y - cy), s.id});
                ++sli_n[s.sli_path];
            }
            std::sort(od.begin(), od.end());
            std::sort(sd.begin(), sd.end());
            for (const auto& [d, id] : od) etm.objs.push_back(id);
            for (const auto& [d, id] : sd) etm.spls.push_back(id);
            // what "replace" puts in: the most used .sco / .sli that the nearest ones do not use
            const auto* o0 = etm.objs.empty() ? nullptr : &*std::find_if(edit_objects.begin(), edit_objects.end(), [&](const auto& o) { return o.id == etm.objs.front(); });
            for (const auto& [p, n] : sco_n)
                if ((!o0 || p != o0->sco_path) && (etm.other_sco.empty() || n > sco_n[etm.other_sco])) etm.other_sco = p;
            const auto* s0 = etm.spls.empty() ? nullptr : &*std::find_if(edit_splines.begin(), edit_splines.end(), [&](const auto& s) { return s.id == etm.spls.front(); });
            for (const auto& [p, n] : sli_n)
                if ((!s0 || p != s0->sli_path) && (etm.other_sli.empty() || n > sli_n[etm.other_sli])) etm.other_sli = p;
            etm.files0 = et_files();
            etm.raw0 = et_files_raw();
            std::error_code ec;
            std::filesystem::create_directories(etm.out_dir, ec);
            log::info("edit_test mapa inicio: " + std::to_string(etm.objs.size()) + " objetos y " + std::to_string(etm.spls.size()) +
                      " splines para usar, reemplazo por " + omsi::path_utf8(etm.other_sco.filename()) + " / " + omsi::path_utf8(etm.other_sli.filename()) +
                      ", pila de deshacer de " + std::to_string(kMaxUndo) + " pasos");
            ui::ui_auto_push("wait 0.2"); // (the keys and the pointer are the test's from here on)
            et_wait_settled("inicio");
            et_plan();
            return;
        }
        // one step a frame (a step that is waiting keeps the queue)
        if (etm.q.empty()) {
            log::info("edit_test mapa DONE ok=" + std::to_string(etm.ok) + " fail=" + std::to_string(etm.fail));
            etm.finished = true;
            return;
        }
        if (etm.q.front()()) etm.q.pop_front();
    };
