    // ---------------------------------------------------------------------------------------------------------------
    // Herramientas > Mallas y splines > Herramientas de calle (omsi/street_tools.hpp has what each one makes):
    // one way / lanes, humps, ends of streets, garage entrances, level crossings, Metrobus, bridges and cuttings, rows
    // of lamps with cables, stops, parallel streets, blocks, oval roundabouts, crossings done again, green wave, a
    // line's route against the map. After OpenAgus / openMapper (AGPL-3.0, see NOTICE.md).
    // Every change is one undo step; files are always new ones, so an undone step finds those it had.
    // ---------------------------------------------------------------------------------------------------------------
    struct StreetTools {
        bool open = false;
        enum Pick { none, bump, dead, drive, level, station, stop, blocks, oval, zone, retype, bay, turn, median, split, draw, fork, stick, walk };
        street::WalkOver walk_o; // a way from sidewalk to sidewalk
        omsi::ui::street_menu::State menu; // the left panel: which page is open
        bool walk_from = false, walk_own = true, walk_have = false;
        street::SymbolOn sym; // a mark, a sign, a railing or an island, by the same two clicks
        bool sym_on = false;
        int sym_kind = 0;
        char sym_text[64] = "SLOW";
        int pick = none;
        bool lmb_was = false;
        struct Spot {
            std::int32_t id = 0;
            float along = 0.f, x = 0.f, y = 0.f, z = 0.f;
            int side = 1; // of the street as laid: > 0 right
        } spot;
        bool ground = false;
        float gx = 0.f, gy = 0.f;
        // the "Calle" section of the spline panel: when it was last drawn, what one of its buttons asked for, the header
        // of the window it opens (1 up and down)
        double panel_t = -10.0;
        std::function<void()> act;
        int go = 0;
        // how far a change goes: 0 the picked streets, 1 up to the crossings, 2 on through them while it is the same street
        int scope = 0;
        std::vector<std::int64_t> scope_key;
        std::vector<std::int32_t> scope_ids;
        double scope_t = -10.0;
        std::filesystem::path kind; // the .sli copied
        std::filesystem::path only_sli; // what st_sli answers while it is set (mod_assistant)
        // a lay-by, a turn lane
        float bay_len = 24.f, bay_deep = 3.f, bay_in = 16.f, bay_out = 12.f;
        bool bay_stop = true;
        float turn_taper = 30.f, turn_len = 30.f;
        bool turn_kerb = false;
        // a street drawn by its corners: 0 on from a street's end, 1 straight, 2 one corner, 3 two
        struct Pt {
            float x = 0.f, y = 0.f, z = 0.f, h = 0.f;
            bool on = false; // on the end of a street that looks that way (h)
        };
        std::vector<Pt> pts;
        int draw_kind = 0;
        float draw_r = 60.f;
        bool draw_par = false; // with the parallels of "Paralelas"
        int fork_shape = 0;    // 0 a Y, 1 a road leaving to the right, 2 to the left
        float fork_angle = 30.f, fork_len = 30.f;
        bool fork_slip = true;
        bool bus_light = true;
        std::function<int(bool)> bus_lights; // (written further down than the Metrobus)
        // options
        int bump_kind = 0;
        float bump_cm = 8.f, taper = 25.f;
        bool smooth = true, redo = true;
        bool circle = true;
        float radius = 11.f, drive_w = 3.5f;
        int level_kind = 0;
        float ask = 600.f, warn = 6.f;
        float plat = 2.4f, plat_len = 40.f;
        int colour = 0, stop_kind = 0;
        char stop_name[96] = "";
        int lamp = 0, lamp_side = 1;
        float lamp_step = 28.f, lamp_in = 0.5f;
        float par = 20.f;
        int par_n = 1;
        bool par_right = true;
        int bx = 3, by = 3;
        float bw = 100.f, bh = 100.f, bturn = 0.f;
        float oa = 30.f, ob = 20.f, oturn = 0.f;
        float zone_r = 60.f;
        float speed = 45.f;
        int wave = 0;
        // streets that came from one: the crossing at the far end has to know which piece it touches
        std::vector<std::vector<std::int32_t>> kin;
        std::size_t kin_n = 0, kin_undo = 0;
        // crossings to be made again / to be made
        struct Redo {
            std::int32_t obj = 0;
            std::shared_ptr<editor::JunctionParams> prm;
            float x = 1e9f, y = 1e9f;      // where it is, should it be another object by then
            std::vector<std::int32_t> ids; // its streets (empty: those it has)
            bool fresh = false;            // none there yet: a new one of these streets
        };
        std::deque<Redo> todo;
        std::deque<std::pair<float, float>> make;
        int redone = 0, redo_bad = 0, made = 0, make_bad = 0;
        bool waiting = false;
        // up and down
        struct Rise {
            bool on = false, at_start = true, at_end = true, pillars = true;
            float high = 6.f, ramp = 80.f;
            int style = 0;
            std::vector<std::vector<std::pair<map::SplineInst, int>>> chains;
            std::vector<std::int32_t> ids, objs;
            std::size_t undo = 0;
            float done = 0.f;
            std::string said;
        } rise;
        bool under = false;
        int under_n = 0;
        // the net
        struct Net {
            std::atomic<bool> done{false};
            std::string err;
            routegen::OsmData d;
            std::int64_t rel = 0;
        };
        std::shared_ptr<Net> net_stops, net_find, net_line;
        char line[24] = "";
        std::vector<std::pair<std::int64_t, std::string>> lines;
        struct Near {
            float x = 0.f, y = 0.f, z = 0.f, d = 1e9f;
            bool here = false; // on a loaded tile
        };
        std::vector<std::vector<Near>> route;
        struct Gap {
            float x = 0.f, y = 0.f, len = 0.f;
        };
        std::vector<Gap> gaps;
        float route_ok = 0.f, route_near = 0.f, route_off = 0.f, route_out = 0.f;
        // green wave
        struct Wave {
            std::atomic<bool> done{false};
            std::vector<std::int32_t> objs;
            std::vector<std::vector<std::int32_t>> ids;
            std::vector<std::shared_ptr<editor::JunctionParams>> prm;
            std::vector<std::vector<map::SplineInst>> packs;
            std::vector<float> dist;
            std::unordered_set<std::int32_t> avenue;
            float cycle = 0.f, band = 0.f;
            int used = 0;
            std::string err;
        };
        std::shared_ptr<Wave> wave_job;
        std::string wave_said;
        // a crossing's mouth being pulled
        int mouth = -1;
        float mouth_d = 0.f;
    } st;

    auto st_find = [&](std::int32_t id) -> map::SplineInst* {
        for (auto& s : edit_splines)
            if (s.id == id) return &s;
        return nullptr;
    };
    auto st_say = [&](const std::string& s) { panel.set_status(s); };
    auto st_redraw = [&](map::SplineInst& s) {
        ++spline_chain_follow_guard; // (the ones linked to it stay where they are)
        set_spline_chunk_offset(s.id, 0.f, 0.f, 0.f);
        remesh_spline(s);
        --spline_chain_follow_guard;
        upsert_transient_spline(s);
        persist_editor_xy(s.position.x, s.position.y);
        if (show_path_rails) ensure_path_rails_for_owner(s.id, false);
        if (s.terrain_align != 0) terrain_align_gpu_dirty = true;
    };
    auto st_add = [&](map::SplineInst s) {
        std::vector<std::int32_t> id;
        alloc_spline_ids(1, id);
        s.id = id[0];
        s.set_id = 0;
        edit_splines.push_back(s);
        transient_splines.push_back(s);
        st_redraw(edit_splines.back());
        return id[0];
    };
    auto st_done = [&]() {
        sync_all_end_markers();
        refresh_editor_lists();
        // (the panel holds the picked street's numbers: the old ones would come back with its next edit)
        if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size() && panel.current_tool() == ui::EditorTool::Spline) {
            const auto sticky = sticky_sli_path, cat = panel.catalog_selected_path();
            show_spline_at(static_cast<std::size_t>(selected_spline));
            sticky_sli_path = sticky; // (what is picked in the catalogue stays picked: the next street to lay, the type to put)
            if (cat.extension() == ".sli") panel.remember_catalog_path(cat);
        }
    };
    auto st_kin = [&](std::int32_t a, std::int32_t b) {
        for (auto& k : st.kin)
            if (std::find(k.begin(), k.end(), a) != k.end()) {
                k.push_back(b);
                return;
            }
        st.kin.push_back({a, b});
    };
    // The crossings follow the piece of a cut street that touches them. cut: streets just cut, with their ends at the
    // crossings as they were: nothing to be made again there.
    auto st_kin_fix = [&](const std::unordered_set<std::int32_t>& cut) {
        for (const auto& [oid, key] : lc.objs) {
            const auto it = lc.by_path.find(key);
            if (it == lc.by_path.end()) continue;
            const map::MapObjectInst* o = nullptr;
            bool changed = false;
            for (auto& id : it->second.ids) {
                changed |= cut.count(id) != 0;
                for (const auto& k : st.kin) {
                    if (std::find(k.begin(), k.end(), id) == k.end()) continue;
                    if (!o)
                        for (const auto& q : edit_objects)
                            if (q.id == oid) o = &q;
                    if (!o) break;
                    float best = 1e9f;
                    std::int32_t now = id;
                    for (const auto m : k)
                        if (const auto* s = st_find(m))
                            for (const float t : {0.f, static_cast<float>(s->length)}) {
                                const auto e = spline::evaluate_spline(*s, t);
                                if (const float d = std::hypot(e.x - o->position.x, e.y - o->position.y); d < best - 0.01f) best = d, now = m;
                            }
                    if (now != id) id = now, changed = true;
                    break;
                }
            }
            if (changed && lc_sig(it->second.ids, it->second.sig) && it->second.simple) lc_write_note(it->first, it->second);
        }
    };
    // takes [a, b] out of a street; what is left before keeps its id (0: nothing left there)
    auto st_cut = [&](std::int32_t id, float a, float b) -> std::pair<std::int32_t, std::int32_t> {
        auto* p = st_find(id);
        if (!p) return {0, 0};
        const map::SplineInst s = *p;
        const bool l = a > 0.3f, r = b < s.length - 0.3f;
        if (!l && !r) {
            erase_spline_by_id(id);
            return {0, 0};
        }
        const auto next_of = [&](std::int32_t now) { // the one after it is linked to whichever piece ends there
            for (auto& o : edit_splines)
                if (o.id == s.next_id && o.prev_id == id) o.prev_id = now, upsert_transient_spline(o);
        };
        const auto prev_of = [&](std::int32_t now) {
            for (auto& o : edit_splines)
                if (o.id == s.prev_id && o.next_id == id) o.next_id = now, upsert_transient_spline(o);
        };
        auto first = l ? street::piece(s, 0.f, a) : street::piece(s, b, s.length);
        first.id = id;
        first.set_id = 0;
        *p = first;
        st_redraw(*p);
        if (!r) {
            next_of(0);
            st_kin_fix({id});
            return {id, 0};
        }
        if (!l) {
            prev_of(0);
            st_kin_fix({id});
            return {0, id};
        }
        const auto n = st_add(street::piece(s, b, s.length)); // (p is not good any more)
        next_of(n);
        st_kin(id, n);
        st_kin_fix({id, n});
        return {id, n};
    };
    auto st_dir = [&]() {
        auto name = cfg.global.root.filename();
        if (name.empty()) name = cfg.global.root.parent_path().filename();
        return street::models_dir(cfg.omsi_root) / name;
    };
    // a result as an object on the map; 0 + a message when it could not be made
    auto st_write = [&](const editor::JunctionResult& r, const char* stem, const std::string& extra) {
        static int n = 0;
        std::string err;
        const auto dir = st_dir();
        std::error_code ec;
        std::string name;
        do name = std::string(stem) + "_" + std::to_string(static_cast<long long>(std::time(nullptr))) + "_" + std::to_string(++n);
        while (std::filesystem::exists(dir / (name + ".sco"), ec));
        const auto f = street::write_object(r, dir, name, cfg.omsi_root, extra, err);
        if (f.empty()) st_say(err);
        return f;
    };
    auto st_put = [&](const std::filesystem::path& sco, float x, float y, float z, float yaw, std::int32_t parent = 0, std::vector<std::string> strings = {}) {
        map::MapObjectInst o{};
        const auto* sc = sco::load_sco(sco);
        if (!sc) return 0;
        o.id = next_object_id();
        o.sco_path = sco;
        o.position.x = x, o.position.y = y;
        o.position.z = z - terrain_add(sco::skip_terrain_add(*sc), x, y);
        o.rotation_deg.x = std::fmod(yaw + 720.f, 360.f);
        fill_sco_map_extras(o);
        for (std::size_t i = 0; i < strings.size(); ++i) {
            if (o.strings.size() <= i) o.strings.emplace_back();
            if (!strings[i].empty()) o.strings[i] = strings[i];
        }
        o.varparent_id = parent;
        const auto id = o.id;
        edit_objects.push_back(o);
        transient_objects.push_back(o);
        spawn_editor_object_gpu(edit_objects.back());
        persist_editor_xy(x, y);
        return static_cast<int>(id);
    };
    auto st_height = [&](const map::MapObjectInst& o) { // of the world
        const auto* sc = sco::load_sco(o.sco_path);
        return o.position.z + (sc ? terrain_add(sco::skip_terrain_add(*sc), o.position.x, o.position.y) : 0.f);
    };
    // the whole road some streets are part of. how: 1 up to the crossings, 2 on through them while it is the same street
    auto st_run = [&](const std::vector<std::int32_t>& from, int how) {
        std::vector<std::int32_t> out = from;
        if (how == 0) return out;
        std::unordered_set<std::int32_t> have(from.begin(), from.end());
        const auto crossing = [&](std::int32_t id, float x, float y) { // the one a street comes to there
            const LiveCross::Entry* best = nullptr;
            float bd = 1e9f;
            for (const auto& [oid, key] : lc.objs) {
                const auto it = lc.by_path.find(key);
                if (it == lc.by_path.end() || std::find(it->second.ids.begin(), it->second.ids.end(), id) == it->second.ids.end()) continue;
                for (const auto& o : edit_objects) {
                    if (o.id != oid) continue;
                    const float d = std::hypot(o.position.x - x, o.position.y - y);
                    if (d < it->second.reach + 12.f && d < bd) bd = d, best = &it->second;
                    break;
                }
            }
            return best;
        };
        const auto same = [&](const map::SplineInst& a, const map::SplineInst& b) {
            if (a.sli_path == b.sli_path) return true;
            const auto root = [&](const std::filesystem::path& p) {
                const auto o = street::original_of(p, cfg.omsi_root);
                return (o.empty() ? p : o).filename();
            };
            return root(a.sli_path) == root(b.sli_path);
        };
        for (std::size_t i = 0; i < out.size() && out.size() < 400; ++i) {
            const auto* s = st_find(out[i]);
            if (!s || !lc_has_cars(*s)) continue;
            for (const bool end : {false, true}) {
                const auto t = spline::evaluate_spline(*s, end ? static_cast<float>(s->length) : 0.f);
                const float h = t.heading_rad + (end ? 0.f : 3.14159265f), dx = std::sin(h), dy = std::cos(h);
                const auto* cr = crossing(s->id, t.x, t.y);
                if (cr && how == 1) continue;
                // (a hump, a change of width... stands in for a stretch: its place is one of the two ends)
                const auto filled = [&](float x, float y) {
                    return std::any_of(edit_objects.begin(), edit_objects.end(), [&](const auto& o) {
                        return (std::hypot(o.position.x - x, o.position.y - y) < 1.5f || std::hypot(o.position.x - t.x, o.position.y - t.y) < 1.5f) &&
                               o.sco_path.native().find(L"f4_calles") != std::wstring::npos;
                    });
                };
                std::int32_t next = 0;
                float best = 1e9f;
                for (const auto& o : edit_splines) {
                    if (o.id == s->id || std::fabs(o.position.x - t.x) > o.length + 95.f || std::fabs(o.position.y - t.y) > o.length + 95.f) continue;
                    if (cr && std::find(cr->ids.begin(), cr->ids.end(), o.id) == cr->ids.end()) continue;
                    if (!lc_has_cars(o)) continue;
                    for (const bool e : {false, true}) {
                        const auto q = spline::evaluate_spline(o, e ? static_cast<float>(o.length) : 0.f);
                        const float vx = q.x - t.x, vy = q.y - t.y, d = std::hypot(vx, vy);
                        const bool touch = d < 1.f;
                        if (d > (cr ? 95.f : 62.f) || std::fabs(q.z - t.z) > (touch ? 1.f : 4.f)) continue;
                        const float bend = std::fabs(street_wrap((q.heading_rad + (e ? 3.14159265f : 0.f) - h) * 57.2957795f));
                        if (bend > (cr ? 35.f : touch ? 60.f : 25.f)) continue;
                        const float along = vx * dx + vy * dy, off = std::fabs(vx * dy - vy * dx);
                        if (!touch && (along < 0.8f * d || (!cr && off > 0.15f * d + 1.f))) continue;
                        if (const float score = bend + off * 2.f + (cr ? 0.f : d); score < best) {
                            if (cr ? !same(o, *s) : !touch && !filled(q.x, q.y)) continue;
                            best = score, next = o.id;
                        }
                    }
                }
                if (next != 0 && have.insert(next).second) out.push_back(next);
            }
        }
        return out;
    };
    // the streets a change is for: the picked ones, as far as "Alcance" says
    auto st_scope = [&]() {
        auto v = row_splines();
        if (st.scope == 0 || v.empty()) return v;
        std::vector<std::int64_t> key{st.scope, static_cast<std::int64_t>(edit_splines.size()), static_cast<std::int64_t>(edit_objects.size()), static_cast<std::int64_t>(undo_stack.size())};
        for (const int i : v) key.push_back(edit_splines[static_cast<std::size_t>(i)].id);
        if (key != st.scope_key || glfwGetTime() - st.scope_t > 1.5) { // (asked for every frame)
            std::vector<std::int32_t> ids;
            for (const int i : v) ids.push_back(edit_splines[static_cast<std::size_t>(i)].id);
            st.scope_ids = st_run(ids, st.scope);
            st.scope_key = std::move(key), st.scope_t = glfwGetTime();
        }
        v.clear();
        const std::unordered_set<std::int32_t> in(st.scope_ids.begin(), st.scope_ids.end());
        for (std::size_t i = 0; i < edit_splines.size(); ++i)
            if (in.count(edit_splines[i].id)) v.push_back(static_cast<int>(i));
        return v;
    };
    // those streets one after the other: rows of {id, +1 / -1 (laid against the row)}
    auto st_chains = [&]() {
        std::vector<std::int32_t> left;
        const auto which = st_scope();
        for (const int i : which)
            if (lc_has_cars(edit_splines[static_cast<std::size_t>(i)])) left.push_back(edit_splines[static_cast<std::size_t>(i)].id);
        std::vector<std::vector<std::pair<std::int32_t, int>>> out;
        std::unordered_map<std::int32_t, std::array<spline::SplineSample, 2>> tips;
        for (const int i : which) {
            const auto& s = edit_splines[static_cast<std::size_t>(i)];
            tips[s.id] = {spline::evaluate_spline(s, 0.f), spline::evaluate_spline(s, s.length)};
        }
        const auto tip = [&](std::int32_t id, bool end) { return tips[id][end ? 1 : 0]; };
        const auto grow = [&](std::vector<std::pair<std::int32_t, int>>& c, bool front) {
            for (bool any = true; any;) {
                any = false;
                const auto [id, dir] = front ? c.front() : c.back();
                const auto t = tip(id, front ? dir < 0 : dir > 0);
                for (std::size_t k = 0; k < left.size() && !any; ++k)
                    for (const bool e : {false, true}) {
                        const auto q = tip(left[k], e);
                        if (std::hypot(q.x - t.x, q.y - t.y) > 1.f || std::fabs(q.z - t.z) > 1.f) continue;
                        const int d = e == front ? 1 : -1;
                        if (front) c.insert(c.begin(), {left[k], d});
                        else c.push_back({left[k], d});
                        left.erase(left.begin() + static_cast<std::ptrdiff_t>(k));
                        any = true;
                        break;
                    }
            }
        };
        while (!left.empty()) {
            std::vector<std::pair<std::int32_t, int>> c{{left.front(), 1}};
            left.erase(left.begin());
            grow(c, false);
            grow(c, true);
            out.push_back(std::move(c));
        }
        return out;
    };
    // the crossings (with their options kept) near a point, made again
    auto st_redo_at = [&](float x, float y, float r, bool all) {
        int n = 0;
        for (const auto& o : edit_objects) {
            if (std::hypot(o.position.x - x, o.position.y - y) > r || o.id == junc.preview_obj || o.id == junc.edit_obj) continue;
            const auto key = omsi::path_utf8(o.sco_path);
            const bool live = lc.by_path.count(key) != 0;
            if (live && !all && lc.adapt) continue; // (it does so by itself)
            if (!live) {
                const auto* sc = sco::load_sco(o.sco_path);
                if (!sc || std::count_if(sc->paths.begin(), sc->paths.end(), [](const auto& p) { return p.type == 0; }) < 2) continue;
                editor::JunctionNote note;
                if (!editor::read_junction_note(o.sco_path, cfg.omsi_root, note)) continue;
            }
            if (std::any_of(st.todo.begin(), st.todo.end(), [&](const auto& t) { return t.obj == o.id; })) continue;
            st.todo.push_back({o.id, nullptr});
            ++n;
        }
        if (n) st.waiting = true;
        return n;
    };
    auto st_redo_ends = [&](const std::vector<std::array<float, 2>>& at) {
        if (st.redo)
            for (const auto& p : at) st_redo_at(p[0], p[1], 45.f, false);
    };
    auto st_ends = [&](const map::SplineInst& s, std::vector<std::array<float, 2>>& at) {
        for (const float t : {0.f, static_cast<float>(s.length)}) {
            const auto e = spline::evaluate_spline(s, t);
            at.push_back({e.x, e.y});
        }
    };
    // does another street go on from here (not a crossing)?
    auto st_goes_on = [&](float x, float y, const std::unordered_set<std::int32_t>& but) {
        for (const auto& o : edit_splines) {
            if (but.count(o.id) || std::fabs(o.position.x - x) > o.length + 2.f || std::fabs(o.position.y - y) > o.length + 2.f || !lc_has_cars(o)) continue;
            for (const float t : {0.f, static_cast<float>(o.length)}) {
                const auto e = spline::evaluate_spline(o, t);
                if (std::hypot(e.x - x, e.y - y) < 0.8f) return true;
            }
        }
        return false;
    };

    // ---- one way, lanes ----
    auto st_ways = [&](int how) { // 0 along the row, 1 against it, 2 both ways
        struct Do {
            std::int32_t id;
            std::filesystem::path sli;
        };
        std::vector<Do> v;
        std::string err;
        for (const auto& c : st_chains())
            for (const auto& [id, dir] : c) {
                const auto* s = st_find(id);
                const auto def = s ? spline::load_sli_shared(s->sli_path) : nullptr;
                if (!def) continue; // (its .sli is not there, or cannot be read)
                const int h = how == 2 ? 2 : (how == 0) == (dir > 0) != static_cast<bool>(s->mirror) ? 0 : 1;
                auto f = street::generated_ways(s->sli_path, h, err);
                if (f.empty()) {
                    auto d = *def;
                    if (!street::set_ways(d, h, street::drives_left(d))) continue;
                    f = street::write_variant(d, s->sli_path, cfg.omsi_root, h == 2 ? "doble" : "mano", err);
                }
                if (!f.empty()) v.push_back({id, f});
            }
        if (v.empty()) return st_say(err.empty() ? omsi::ui::i18n::tr_lit("Elegí una o más calles con carriles para autos.") : err);
        push_undo("street_ways");
        std::vector<std::array<float, 2>> at;
        for (const auto& d : v)
            if (auto* s = st_find(d.id)) {
                s->sli_path = d.sli;
                st_ends(*s, at);
                st_redraw(*s);
            }
        st_done();
        st_redo_ends(at);
        st_say(std::to_string(v.size()) + omsi::ui::i18n::tr_lit(" calles cambiadas de sentido (Ctrl+Z lo deshace)"));
    };
    auto st_lane = [&](bool more, int side) { // side: of the row, > 0 right
        namespace i18n = omsi::ui::i18n;
        const auto chains = st_chains();
        std::unordered_set<std::int32_t> mine;
        for (const auto& c : chains)
            for (const auto& q : c) mine.insert(q.first);
        struct Do {
            std::int32_t id;
            int side, gone;
            std::filesystem::path sli;
        };
        std::vector<Do> v;
        std::string err;
        for (const auto& c : chains)
            for (const auto& [id, dir] : c) {
                const auto* s = st_find(id);
                const auto def = s ? spline::load_sli_shared(s->sli_path) : nullptr;
                if (!def) continue;
                Do d{id, side * dir * (s->mirror ? -1 : 1), -1, {}};
                const auto w = more ? street::with_lane(*def, d.side) : street::without_lane(*def, d.side, d.gone);
                if (!w) {
                    err = more ? i18n::tr_lit("Esa calle no tiene carriles para autos.") : i18n::tr_lit("De ese lado queda un solo carril de esa mano.");
                    continue;
                }
                d.sli = street::write_variant(*w, s->sli_path, cfg.omsi_root, "carril", err);
                if (!d.sli.empty()) v.push_back(d);
            }
        if (v.empty()) return st_say(err.empty() ? i18n::tr_lit("Elegí una o más calles con carriles para autos.") : err);
        push_undo("street_lane");
        std::vector<std::array<float, 2>> at;
        int tapers = 0;
        for (const auto& d : v) {
            const auto s = *st_find(d.id);
            st_ends(s, at);
            const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
            const bool t0 = st.smooth && st_goes_on(e0.x, e0.y, mine), t1 = st.smooth && st_goes_on(e1.x, e1.y, mine);
            const float T = (std::min)(st.taper, (s.length - 4.f) / static_cast<float>((std::max)(1, (t0 ? 1 : 0) + (t1 ? 1 : 0))));
            auto id = d.id;
            const auto taper = [&](float a, float b, bool start) { // from the street that goes on to the changed one
                auto p = street::piece(s, a, b);
                if (!more) p.sli_path = d.sli;
                const auto r = street::make_widening(p, d.side, more == start);
                const auto f = st_write(r, "transicion", {});
                if (f.empty()) return false;
                const auto [l, rr] = st_cut(id, start ? 0.f : st_find(id)->length - T, start ? T : st_find(id)->length);
                id = start ? rr : l;
                junc_spawn(f, r.cx, r.cy, r.cz, true);
                ++tapers;
                return true;
            };
            if (T >= 5.f && t1) taper(s.length - T, s.length, false);
            if (T >= 5.f && t0) taper(0.f, T, true);
            if (auto* q = st_find(id)) {
                q->sli_path = d.sli;
                if (d.gone >= 0) street::drop_path_rules(q->path_rules, d.gone);
                st_redraw(*q);
            }
        }
        st_done();
        st_redo_ends(at);
        char b[200];
        std::snprintf(b, sizeof b, more ? i18n::tr_lit("Carril agregado en %d calles, %d transiciones de ancho") : i18n::tr_lit("Carril sacado en %d calles, %d transiciones de ancho"),
                      static_cast<int>(v.size()), tapers);
        st_say(b);
    };

    // ---- things put at a place of a street ----
    auto st_bump = [&](const StreetTools::Spot& at) {
        namespace i18n = omsi::ui::i18n;
        const auto* s = st_find(at.id);
        if (!s) return;
        const float L = street::kBumpLength;
        if (s->length < L + 2.f) return st_say(i18n::tr_lit("La calle es muy corta para eso."));
        const float a = (std::clamp)(at.along - L * 0.5f, 1.f, s->length - L - 1.f);
        const auto r = street::make_bump(street::piece(*s, a, a + L), st.bump_kind, st.bump_cm * 0.01f);
        push_undo("street_bump");
        const auto f = st_write(r, st.bump_kind == 0 ? "lomo" : st.bump_kind == 1 ? "cruce_elevado" : "baden", {});
        if (f.empty()) return;
        st_cut(at.id, a, a + L);
        junc_spawn(f, r.cx, r.cy, r.cz, true);
        st_done();
        st_say(i18n::tr_lit("Listo (Ctrl+Z lo deshace)"));
    };
    // the height of whatever is drawn there, from a little over the way: not a car's roof, nor a tree
    auto st_top = [&](float x, float y, float from) {
        if (const auto h = renderer.pick_surface_hit_z(x, y, from, 0.f, 0.f, -1.f)) return *h;
        return sample_terrain_editor_xy(x, y);
    };
    auto st_walk = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto w = st.walk_o;
        const float L = (std::max)(0.1f, std::hypot(w.bx - w.ax, w.by - w.ay));
        const float hz = 3.f;
        const float ta = sample_terrain_editor_xy(w.ax, w.ay), tb = sample_terrain_editor_xy(w.bx, w.by);
        const float za = st_top(w.ax, w.ay, ta + hz), zb = st_top(w.bx, w.by, tb + hz);
        const auto height = [&](float x, float y) {
            const float q = (std::clamp)(((x - w.ax) * (w.bx - w.ax) + (y - w.ay) * (w.by - w.ay)) / (L * L), 0.f, 1.f);
            return st_top(x, y, za + (zb - za) * q + 0.4f);
        };
        w.walk_tex.clear(), w.road_tex.clear();
        if (st.walk_own) {
            w.walk_tex = renderer.pick_surface_texture(w.ax, w.ay, za + 0.4f, 0.f, 0.f, -1.f, nullptr, 0);
            w.road_tex = renderer.pick_surface_texture((w.ax + w.bx) * 0.5f, (w.ay + w.by) * 0.5f, (za + zb) * 0.5f + 0.4f, 0.f, 0.f, -1.f, nullptr, 0);
        }
        static int n = 0;
        std::string err;
        const auto r = street::make_walk(w, height, st_dir(), "peatonal_" + std::to_string(static_cast<long long>(std::time(nullptr))) + "_" + std::to_string(++n), err);
        if (r.cut.empty() && r.slab.empty() && r.paint.empty()) log::info("street walk: nothing made: " + err);
        if (r.cut.empty() && r.slab.empty() && r.paint.empty()) return st_say(err.empty() ? i18n::tr_lit("Ahí no encontré ningún cordón para bajar.") : err);
        push_undo("street_walk");
        for (const auto& f : {r.cut, r.slab, r.paint})
            if (!f.empty()) st_put(f, r.x, r.y, r.z, 0.f);
        st.walk_have = true;
        log::info("street walk: " + std::to_string(L) + " m, " + std::to_string(r.kerbs) + " kerbs" + (r.cut.empty() ? "" : ", brought down"));
        st_say(r.kerbs == 2 ? i18n::tr_lit("Listo (Ctrl+Z lo deshace)") : r.kerbs == 1 ? i18n::tr_lit("Listo, pero de un lado no encontré cordón para bajar.") : i18n::tr_lit("Listo, sin bajadas: no encontré cordones."));
    };
    auto st_symbol = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto w = st.sym;
        w.ax = st.walk_o.ax, w.ay = st.walk_o.ay, w.bx = st.walk_o.bx, w.by = st.walk_o.by;
        const float L = (std::max)(0.1f, std::hypot(w.bx - w.ax, w.by - w.ay));
        const float za = st_top(w.ax, w.ay, sample_terrain_editor_xy(w.ax, w.ay) + 3.f), zb = st_top(w.bx, w.by, sample_terrain_editor_xy(w.bx, w.by) + 3.f);
        const bool along = w.what >= street::symbol_island;
        const auto height = [&](float x, float y) {
            const float q = along ? (std::clamp)(((x - w.ax) * (w.bx - w.ax) + (y - w.ay) * (w.by - w.ay)) / (L * L), 0.f, 1.f) : 0.f;
            return st_top(x, y, za + (zb - za) * q + 0.4f);
        };
        static int n = 0;
        std::string err;
        const auto r = street::make_symbol(w, height, st_dir(), "marca_" + std::to_string(static_cast<long long>(std::time(nullptr))) + "_" + std::to_string(++n), err);
        log::info("street symbol " + std::to_string(w.what) + (r.paint.empty() ? ": nothing made: " + err : ": " + path_utf8(r.paint.filename())));
        if (r.paint.empty()) return st_say(err.empty() ? i18n::tr_lit("no se pudo escribir sco") : err);
        push_undo("street_symbol");
        st_put(r.paint, r.x, r.y, r.z, 0.f);
        st_say(i18n::tr_lit("Listo (Ctrl+Z lo deshace)"));
    };
    auto st_dead_end = [&](const StreetTools::Spot& at) {
        const auto* s = st_find(at.id);
        if (!s) return;
        const auto r = street::make_dead_end(*s, at.along < s->length * 0.5f, st.circle ? st.radius : 0.f);
        push_undo("street_dead_end");
        const auto f = st_write(r, "sin_salida", {});
        if (f.empty()) return;
        junc_spawn(f, r.cx, r.cy, r.cz, true);
        st_say(omsi::ui::i18n::tr_lit("Calle sin salida terminada (Ctrl+Z lo deshace)"));
    };
    auto st_drive = [&](const StreetTools::Spot& at) {
        const auto* s = st_find(at.id);
        if (!s) return;
        const auto r = street::make_driveway(*s, at.along, at.side, st.drive_w);
        push_undo("street_driveway");
        const auto f = st_write(r, "entrada", {});
        if (f.empty()) return;
        junc_spawn(f, r.cx, r.cy, r.cz, true);
        st_say(omsi::ui::i18n::tr_lit("Entrada de garaje puesta (Ctrl+Z lo deshace)"));
    };
    auto st_has_rails = [&](const map::SplineInst& s) {
        const auto def = spline::load_sli_shared(s.sli_path);
        return def && std::any_of(def->paths.begin(), def->paths.end(), [](const auto& p) { return p.typ == 2; }) && !lc_has_cars(s);
    };
    auto st_level = [&](const StreetTools::Spot& at) {
        namespace i18n = omsi::ui::i18n;
        const auto* s0 = st_find(at.id);
        if (!s0) return;
        const auto s = *s0;
        // the tracks that cut the street's middle line near there
        std::vector<map::SplineInst> tr;
        for (const auto& t : edit_splines) {
            if (t.id == s.id || std::fabs(t.position.x - at.x) > t.length + 40.f || std::fabs(t.position.y - at.y) > t.length + 40.f || !st_has_rails(t)) continue;
            float best = 1e9f;
            for (float a = (std::max)(0.f, at.along - 20.f); a <= (std::min)(static_cast<float>(s.length), at.along + 20.f); a += 0.5f) {
                const auto p = spline::evaluate_spline(s, a);
                const float u = street_along(t, p.x, p.y);
                if (u < 1.f || u > t.length - 1.f) continue;
                const auto q = spline::evaluate_spline(t, u);
                if (std::fabs(q.z - p.z) < 2.5f) best = (std::min)(best, std::hypot(q.x - p.x, q.y - p.y));
            }
            if (best < 0.6f) tr.push_back(t);
        }
        if (tr.empty()) return st_say(i18n::tr_lit("Cerca de ahí no hay una vía que corte la calle al mismo nivel."));
        const auto x = street::make_level_crossing(s, tr, at.along, st.level_kind, st.ask, st.warn);
        if (!x.r.error.empty()) return st_say(x.r.error);
        push_undo("level_crossing");
        const auto f = st_write(x.r, "paso_a_nivel", st.level_kind == 3 ? std::string{} : x.program);
        if (f.empty()) return;
        st_cut(s.id, x.street_a, x.street_b);
        for (std::size_t i = 0; i < tr.size(); ++i) st_cut(tr[i].id, x.track[i].first, x.track[i].second);
        const auto id = junc_spawn(f, x.r.cx, x.r.cy, x.r.cz, true);
        for (const auto& p : x.posts) // (their lights are the crossing's third: "2")
            st_put(street::barrier_sco(cfg.omsi_root, p.reach, st.level_kind), p.x, p.y, p.z, p.heading, id, {"2"});
        scenery_scripts.sync(edit_objects, cfg.omsi_root);
        junc_ai_now(x.r.cx, x.r.cy);
        st_done();
        char b[200];
        std::snprintf(b, sizeof b, i18n::tr_lit("Paso a nivel de %d vías con %d señales (Ctrl+Z lo deshace)"), static_cast<int>(tr.size()), static_cast<int>(x.posts.size()));
        st_say(b);
    };

    // ---- stops ----
    auto st_crowd = [&](float x, float y, float z, float yaw) { // people only wait on the places of such an object
        const auto f = cfg.omsi_root / "Sceneryobjects" / "Generic" / "people_standing_small.sco";
        std::error_code ec;
        if (std::filesystem::exists(f, ec)) st_put(f, x, y, z, yaw);
    };
    // beside the kerb of a street, for the buses that go by on that side; deep: in a lay-by of that depth
    auto st_stop_at = [&](const StreetTools::Spot& at, int kind, const std::string& name, float deep = 0.f) {
        const auto* s0 = st_find(at.id);
        if (!s0) return false;
        const auto s = *s0;
        const auto def = spline::load_sli_shared(s.sli_path);
        const auto c = street::carriageway(*def);
        const auto e = street::edges(*def);
        if (!c.ok) return false;
        const bool hi = (at.side > 0) != static_cast<bool>(s.mirror);
        const float back = (kind == 1 ? 1.45f : 0.55f) + deep, g = hi ? 1.f : -1.f, lat = hi ? c.r + back : c.l - back;
        const bool walk = std::fabs(hi ? e.r - c.r : e.l - c.l) > 0.4f;
        const auto p = spline::evaluate_spline(s, at.along, lat, walk ? (hi ? e.zr : e.zl) : c.z);
        const float yaw = p.heading_rad * 57.2957795f + (at.side > 0 ? 0.f : 180.f);
        const int id = st_put(street::stop_sco(cfg.omsi_root, kind, st.colour), p.x, p.y, p.z, yaw, 0, {name});
        if (!id) return false;
        const float w = kind == 1 ? 0.f : 1.f;
        const auto q = spline::evaluate_spline(s, (std::clamp)(at.along + (at.side > 0 ? -3.f : 3.f) * w, 0.f, static_cast<float>(s.length)), lat + g * 0.4f, walk ? (hi ? e.zr : e.zl) : c.z);
        st_crowd(q.x, q.y, q.z, yaw);
        return true;
    };
    auto st_find_stops = [&]() {
        namespace zt = omsi::ui::zone_tool;
        const auto a = zt::earth_of({camera.target_x - 700.f, camera.target_y - 700.f}), b = zt::earth_of({camera.target_x + 700.f, camera.target_y + 700.f});
        if (!a || !b) return st_say(omsi::ui::i18n::tr_lit("El mapa no tiene coordenadas reales."));
        char q[400];
        std::snprintf(q, sizeof q, "[out:json][timeout:30];(node[highway=bus_stop](%.6f,%.6f,%.6f,%.6f);node[public_transport=platform][bus=yes](%.6f,%.6f,%.6f,%.6f););out;", a->first,
                      a->second, b->first, b->second, a->first, a->second, b->first, b->second);
        routegen::keep_answers_in(cfg.omsi_root / ".feditor" / "osm" / "busquedas"); // (what the servers asked for before Feditor was closed)
        auto n = st.net_stops = std::make_shared<StreetTools::Net>();
        std::thread([n, q = std::string(q)] {
            const auto t = routegen::overpass_quick(q, n->err);
            if (!t.empty() && !routegen::parse_osm_json(t, n->d)) n->err = "OpenStreetMap";
            n->done.store(true, std::memory_order_release);
        }).detach();
    };
    // the street under a point: its nearest one within `far`
    auto st_street_at = [&](float x, float y, float far_, StreetTools::Spot& out) {
        float best = far_;
        out = {};
        for (const auto& s : edit_splines) {
            if (std::fabs(s.position.x - x) > s.length + far_ || std::fabs(s.position.y - y) > s.length + far_ || panel.imgui_state().hidden_spline_ids.count(s.id) || !lc_has_cars(s)) continue;
            const float a = (std::clamp)(street_along(s, x, y), 0.f, static_cast<float>(s.length));
            const auto e = spline::evaluate_spline(s, a);
            const float dx = x - e.x, dy = y - e.y, d = std::hypot(dx, dy);
            if (d >= best) continue;
            best = d;
            out.id = s.id, out.along = a, out.x = e.x, out.y = e.y, out.z = e.z;
            out.side = dx * std::cos(e.heading_rad) - dy * std::sin(e.heading_rad) >= 0.f ? 1 : -1;
        }
        return out.id != 0;
    };
    auto st_put_osm_stops = [&](StreetTools::Net& n) {
        namespace zt = omsi::ui::zone_tool;
        namespace i18n = omsi::ui::i18n;
        if (!n.err.empty()) return st_say(n.err);
        std::vector<std::array<float, 2>> have;
        for (const auto& o : edit_objects)
            if (const auto* sc = sco::load_sco(o.sco_path); sc && sc->special == sco::ScoSpecial::Busstop) have.push_back({o.position.x, o.position.y});
        int put = 0, far_ = 0, there = 0;
        bool first = true;
        for (const auto& [id, nd] : n.d.nodes) {
            if (nd.tags.empty()) continue;
            const auto p = zt::map_of(nd.lat, nd.lon, {camera.target_x, camera.target_y});
            if (!p) continue;
            if (std::any_of(have.begin(), have.end(), [&](const auto& h) { return std::hypot(h[0] - p->first, h[1] - p->second) < 22.f; })) {
                ++there;
                continue;
            }
            StreetTools::Spot at;
            if (!st_street_at(p->first, p->second, 25.f, at)) {
                ++far_;
                continue;
            }
            if (first) push_undo("osm_stops"), first = false;
            const auto& name = routegen::tag(nd.tags, "name");
            const int kind = routegen::tag(nd.tags, "shelter") == "yes" ? 1 : 0;
            if (st_stop_at(at, kind, name.empty() ? "Parada " + std::to_string(put + 1) : name)) ++put, have.push_back({p->first, p->second});
        }
        if (put) st_done();
        char b[240];
        std::snprintf(b, sizeof b, i18n::tr_lit("OpenStreetMap: %d paradas puestas, %d ya estaban, %d lejos de una calle del mapa"), put, there, far_);
        st_say(b);
    };

    // ---- Metrobus ----
    auto st_bus_rules = [&](map::SplineInst& s, const std::vector<int>& bus) { // no cars there, as the crossings read it
        for (const int i : bus) {
            std::erase_if(s.path_rules, [&](const auto& r) { return r.path_index == i && r.keyword == "trafficdensity"; });
            s.path_rules.push_back({i, false, "trafficdensity", 0.f, 0});
        }
    };
    // a .sli of ours says at its end which street it was before a Metrobus / a deck
    constexpr const char* kStBus = "Feditor, sin Metrobus:";
    constexpr const char* kStDeck = "Feditor, sin puente:";
    static std::unordered_map<std::string, std::filesystem::path> st_bases; // (asked for every frame)
    auto st_base = [&](const std::filesystem::path& sli, const char* what) {
        const auto key = omsi::path_utf8(sli) + "|" + what;
        if (const auto it = st_bases.find(key); it != st_bases.end()) return it->second;
        std::filesystem::path out;
        std::ifstream f(sli);
        std::string l;
        while (out.empty() && std::getline(f, l))
            if (l.rfind(what, 0) == 0 && std::getline(f, l)) {
                while (!l.empty() && l.back() == '\r') l.pop_back();
                out = cfg.omsi_root / std::filesystem::path(reinterpret_cast<const char8_t*>(l.c_str()));
            }
        st_bases[key] = out;
        return out;
    };
    auto st_mark = [&](const std::filesystem::path& sli, const std::filesystem::path& base, const char* what) {
        if (sli.empty() || !st_base(sli, what).empty()) return;
        std::ofstream o(sli, std::ios::app);
        o << "\n" << what << "\n" << omsi::path_utf8(base.lexically_relative(cfg.omsi_root)) << "\n";
        o.close();
        st_bases.clear();
    };
    auto st_plain_of = [&](const std::filesystem::path& sli) { return st_base(sli, kStBus); };
    auto st_bus_sli = [&](const std::filesystem::path& plain, float pl, float pr, std::vector<int>& bus, std::string& err) {
        const auto def = spline::load_sli_shared(plain);
        const auto w = def ? street::with_busway(*def, pl, pr, bus) : std::nullopt;
        if (!w) return std::filesystem::path{};
        const auto f = street::write_variant(*w, plain, cfg.omsi_root, "metrobus", err);
        st_mark(f, plain, kStBus);
        return f;
    };
    auto st_metrobus = [&](bool on) {
        namespace i18n = omsi::ui::i18n;
        struct Do {
            std::int32_t id;
            std::filesystem::path sli;
            std::vector<int> bus;
        };
        std::vector<Do> v;
        std::string err;
        for (const auto& c : st_chains())
            for (const auto& [id, dir] : c) {
                const auto* s = st_find(id);
                if (!s) continue;
                const auto was = st_plain_of(s->sli_path);
                if (!on) {
                    if (!was.empty()) v.push_back({id, was, {}});
                    continue;
                }
                if (!was.empty()) continue;
                auto plain = s->sli_path;
                Do d{id, {}, {}};
                d.sli = st_bus_sli(plain, 0.f, 0.f, d.bus, err);
                if (d.sli.empty()) { // too narrow: a lane more on each side
                    const auto def = spline::load_sli_shared(plain);
                    if (!def) continue;
                    auto w = street::with_lane(*def, 1);
                    if (w) w = street::with_lane(*w, -1);
                    if (w) plain = street::write_variant(*w, plain, cfg.omsi_root, "carril", err);
                    if (w && !plain.empty()) d.sli = st_bus_sli(plain, 0.f, 0.f, d.bus, err);
                }
                if (!d.sli.empty()) v.push_back(std::move(d));
            }
        if (v.empty())
            return st_say(!err.empty() ? err
                          : on         ? i18n::tr_lit("Hace falta una avenida de doble mano (las de una mano no llevan Metrobús al medio).")
                                       : i18n::tr_lit("Esas calles no tienen Metrobús hecho con esta herramienta."));
        push_undo("street_metrobus");
        std::vector<std::array<float, 2>> at;
        for (const auto& d : v)
            if (auto* s = st_find(d.id)) {
                s->sli_path = d.sli;
                if (on) st_bus_rules(*s, d.bus);
                else std::erase_if(s->path_rules, [](const auto& r) { return r.keyword == "trafficdensity" && r.value == 0.f; });
                st_ends(*s, at);
                st_redraw(*s);
            }
        st_done();
        if (on && st.bus_light && st.bus_lights) st.bus_lights(true);
        st_redo_ends(at);
        st_say(std::to_string(v.size()) + (on ? i18n::tr_lit(" calles con Metrobús al medio. Ahora poné las estaciones.") : i18n::tr_lit(" calles sin Metrobús")));
    };
    auto st_station = [&](const StreetTools::Spot& at) {
        namespace i18n = omsi::ui::i18n;
        const auto* s0 = st_find(at.id);
        if (!s0) return;
        const auto s = *s0;
        const auto plain = st_plain_of(s.sli_path);
        if (plain.empty()) return st_say(i18n::tr_lit("Primero pasá esa calle a Metrobús."));
        const float P = st.plat_len, T = 14.f, all = P + 2.f * T;
        if (s.length < all + 2.f) return st_say(i18n::tr_lit("La calle es muy corta para la estación."));
        const auto def = spline::load_sli_shared(plain);
        std::vector<int> bus;
        std::string err;
        const auto sli = st_bus_sli(plain, st.plat, st.plat, bus, err);
        if (!def || sli.empty()) return st_say(err);
        const float a = (std::clamp)(at.along - all * 0.5f, 1.f, s.length - all - 1.f);
        auto base = s; // (the textures are looked for beside the plain street)
        base.sli_path = plain;
        const auto in = street::make_busway_end(street::piece(base, a, a + T), *def, st.plat, st.plat, true);
        const auto out = street::make_busway_end(street::piece(base, a + T + P, a + all), *def, st.plat, st.plat, false);
        push_undo("metrobus_station");
        const auto f0 = st_write(in, "estacion_entrada", {}), f1 = st_write(out, "estacion_salida", {});
        if (f0.empty() || f1.empty()) return;
        auto mid = street::piece(s, a + T, a + T + P);
        mid.sli_path = sli;
        mid.prev_id = mid.next_id = 0;
        st_cut(at.id, a, a + all);
        st_bus_rules(mid, bus);
        st_add(mid);
        junc_spawn(f0, in.cx, in.cy, in.cz, true);
        junc_spawn(f1, out.cx, out.cy, out.cz, true);
        // on each platform, right of its lane: the shelter and the stop
        const auto now = spline::load_sli_shared(sli);
        for (const int i : bus) {
            if (!now || static_cast<std::size_t>(i) >= now->paths.size()) break;
            const auto& p = now->paths[static_cast<std::size_t>(i)];
            const bool against = p.direction == 1;
            const float w = street::lane_width(*def, 1), g = against ? -1.f : 1.f;
            const auto e = spline::evaluate_spline(mid, P * 0.5f, p.lateral + g * (w * 0.5f + st.plat * 0.5f), p.height + 0.30f);
            const float yaw = e.heading_rad * 57.2957795f + (against != static_cast<bool>(mid.mirror) ? 180.f : 0.f);
            const std::string name = st.stop_name[0] ? st.stop_name : i18n::tr_lit("Estación Metrobús");
            st_put(street::stop_sco(cfg.omsi_root, 2, st.colour), e.x, e.y, e.z, yaw, 0, {name});
            const float h = yaw * 0.0174532925f;
            for (const float d : {-4.f, 4.f}) st_crowd(e.x + std::sin(h) * d, e.y + std::cos(h) * d, e.z, yaw);
        }
        st_done();
        st_say(i18n::tr_lit("Estación de Metrobús puesta (Ctrl+Z la deshace)"));
    };

    // ---- lamps and cables ----
    auto st_lamps = [&]() {
        namespace i18n = omsi::ui::i18n;
        const auto which = st_scope();
        if (which.empty()) return st_say(i18n::tr_lit("Elegí una o más calles (Ctrl+clic)."));
        const auto sco = street::lamp_sco(cfg.omsi_root, st.lamp);
        if (sco.empty()) return st_say(i18n::tr_lit("no se pudo crear la carpeta"));
        const auto keep = row_obj; // (the places come from "Objetos en fila")
        std::vector<std::vector<RowObjectsState::At>> rows;
        for (const int side : {0, 1}) {
            if (st.lamp_side != 2 && st.lamp_side != side) continue;
            row_obj = {};
            row_obj.side = side;
            row_obj.dist = -st.lamp_in;
            row_obj.spacing = st.lamp_step;
            row_obj.first = st.lamp_step * 0.3f;
            row_obj.on_road = true;
            row_compute(which);
            rows.push_back(row_obj.at);
        }
        row_obj = keep;
        push_undo("street_lamps");
        int n = 0;
        std::string err;
        for (const auto& r : rows) {
            for (const auto& p : r) st_put(sco, p.x, p.y, p.z, p.yaw), ++n;
            if (st.lamp != 2) continue;
            for (std::size_t i = 0; i + 1 < r.size(); i += 8) { // (eight spans an object, so that a tile has its own)
                std::vector<std::array<float, 3>> c;
                for (std::size_t k = i; k < r.size() && k <= i + 8; ++k) c.push_back({r[k].x, r[k].y, r[k].z + street::kCableTop[2] + 0.13f});
                const auto f = street::cables_sco(cfg.omsi_root, c, 0.45f, err);
                if (!f.empty()) st_put(f, c[0][0], c[0][1], c[0][2], 0.f);
            }
        }
        st_done();
        st_say(std::to_string(n) + i18n::tr_lit(" postes puestos (Ctrl+Z lo deshace)"));
    };

    // ---- parallel streets, blocks, ovals ----
    auto st_parallel = [&]() {
        namespace i18n = omsi::ui::i18n;
        const auto chains = st_chains();
        if (chains.empty()) return st_say(i18n::tr_lit("Elegí una o más calles (Ctrl+clic)."));
        push_undo("street_parallel");
        int n = 0, bad = 0;
        for (int k = 1; k <= st.par_n; ++k)
            for (const auto& c : chains) {
                std::int32_t last = 0;
                int last_dir = 0;
                for (const auto& [id, dir] : c) {
                    auto s = street::beside(*st_find(id), (st.par_right ? 1.f : -1.f) * static_cast<float>(dir * k) * st.par);
                    if (s.length < 1.f) {
                        ++bad;
                        last = 0;
                        continue;
                    }
                    const auto now = st_add(s);
                    if (last && last_dir == dir) // (linked as the ones they go beside)
                        if (auto *a = st_find(dir > 0 ? last : now), *b = st_find(dir > 0 ? now : last); a && b) {
                            a->next_id = b->id, b->prev_id = a->id;
                            upsert_transient_spline(*a), upsert_transient_spline(*b);
                        }
                    last = now, last_dir = dir;
                    ++n;
                }
            }
        st_done();
        char b[200];
        std::snprintf(b, sizeof b, i18n::tr_lit("%d calles paralelas; %d no entraban dentro de la curva"), n, bad);
        st_say(b);
    };
    auto st_sli = [&]() { // for streets made from nothing: the catalogue's, or the picked one's
        if (!st.only_sli.empty()) return st.only_sli;
        const auto c = panel.catalog_selected_path();
        if (c.extension() == ".sli") return c;
        const auto v = row_splines();
        return v.empty() ? std::filesystem::path{} : edit_splines[static_cast<std::size_t>(v.front())].sli_path;
    };
    auto st_blocks = [&](float x, float y) {
        namespace i18n = omsi::ui::i18n;
        const auto sli = st_sli();
        const auto def = sli.empty() ? nullptr : spline::load_sli_shared(sli);
        if (!def) return st_say(i18n::tr_lit("Elegí una calle en el mapa o un .sli en el catálogo."));
        const float W = st.bw * static_cast<float>(st.bx), H = st.bh * static_cast<float>(st.by), t = st.bturn * 0.0174532925f, ct = std::cos(t), sn = std::sin(t);
        const auto at = [&](float u, float v) { return std::array{x + u * ct + v * sn, y + v * ct - u * sn}; };
        const auto z = [&](float u, float v) {
            const auto p = at(u, v);
            return sample_terrain_editor_xy(p[0], p[1]);
        };
        // (one plane for all of them, so that they meet at the same height)
        const float z00 = z(-W / 2, -H / 2), z10 = z(W / 2, -H / 2), z01 = z(-W / 2, H / 2), z11 = z(W / 2, H / 2);
        const float mz = (z00 + z10 + z01 + z11) / 4.f, gu = (z10 + z11 - z00 - z01) / (2.f * W), gv = (z01 + z11 - z00 - z10) / (2.f * H);
        push_undo("street_blocks");
        const auto lay = [&](float u, float v, float len, bool north) {
            map::SplineInst s{};
            s.sli_path = sli;
            const auto p = at(u, v);
            s.position.x = p[0], s.position.y = p[1], s.position.z = mz + gu * u + gv * v;
            s.heading_deg = st.bturn + (north ? 0.f : 90.f);
            s.length = len;
            s.start_grad = s.end_grad = (north ? gv : gu) * 100.f;
            s.is_spline_h = false;
            st_add(s);
        };
        for (int i = 0; i <= st.bx; ++i) lay(-W / 2 + st.bw * static_cast<float>(i), -H / 2, H, true);
        for (int j = 0; j <= st.by; ++j) lay(-W / 2, -H / 2 + st.bh * static_cast<float>(j), W, false);
        for (int i = 0; i <= st.bx; ++i)
            for (int j = 0; j <= st.by; ++j) {
                const auto p = at(-W / 2 + st.bw * static_cast<float>(i), -H / 2 + st.bh * static_cast<float>(j));
                st.make.emplace_back(p[0], p[1]);
            }
        st.waiting = true;
        st_done();
        st_say(i18n::tr_lit("Calles puestas; se están haciendo los cruces..."));
    };
    struct StArc {
        float x, y, heading, radius, length; // from the middle, before turning
    };
    auto st_oval_arcs = [&]() {
        const float A = (std::max)(st.oa, st.ob), B = (std::max)(st.ob, A * 0.5f), k = 0.70710678f, D = (A - B) / (2.f * k - 1.f), r = A - D * k, R = B + D * k, q = 1.5707963f;
        // (against the clock: 0 is the right tip, then the top...)
        std::vector<StArc> v;
        const float c[4][3] = {{A - r, 0.f, r}, {0.f, B - R, R}, {r - A, 0.f, r}, {0.f, R - B, R}};
        for (int i = 0; i < 4; ++i) {
            const float th = -0.78539816f + q * static_cast<float>(i);
            v.push_back({c[i][0] + c[i][2] * std::cos(th), c[i][1] + c[i][2] * std::sin(th), -th * 57.2957795f, -c[i][2], c[i][2] * q});
        }
        return v;
    };
    auto st_oval_splines = [&](float x, float y, float z) {
        std::vector<map::SplineInst> v;
        const float t = st.oturn * 0.0174532925f, ct = std::cos(t), sn = std::sin(t);
        for (const auto& a : st_oval_arcs()) {
            map::SplineInst s{};
            s.position.x = x + a.x * ct + a.y * sn, s.position.y = y + a.y * ct - a.x * sn, s.position.z = z;
            s.heading_deg = std::fmod(a.heading + st.oturn + 720.f, 360.f);
            s.radius = a.radius, s.length = a.length;
            v.push_back(s);
        }
        return v;
    };
    auto st_oval = [&](float x, float y) {
        namespace i18n = omsi::ui::i18n;
        auto sli = st_sli();
        StreetTools::Spot near_;
        if (sli.empty() && st_street_at(x, y, 60.f, near_)) sli = st_find(near_.id)->sli_path;
        const auto def = sli.empty() ? nullptr : spline::load_sli_shared(sli);
        if (!def) return st_say(i18n::tr_lit("Elegí una calle en el mapa o un .sli en el catálogo."));
        const int how = street::drives_left(*def) ? 1 : 0;
        std::string err;
        auto one = street::generated_ways(sli, how, err);
        if (one.empty()) {
            auto d = *def;
            if (street::set_ways(d, how, false)) one = street::write_variant(d, sli, cfg.omsi_root, "mano", err);
        }
        if (one.empty()) return st_say(err.empty() ? i18n::tr_lit("Esa calle no tiene carriles para autos.") : err);
        // its height: the streets' that come in, or the ground's
        float z = sample_terrain_editor_xy(x, y);
        if (st_street_at(x, y, (std::max)(st.oa, st.ob), near_)) z = near_.z;
        const auto ring = st_oval_splines(x, y, z);
        std::vector<std::array<float, 2>> poly;
        for (const auto& s : ring)
            for (int i = 0; i < 16; ++i) {
                const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(i) / 16.f);
                poly.push_back({e.x, e.y});
            }
        const auto inside = [&](float px, float py) {
            bool in = false;
            for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
                if ((poly[i][1] > py) != (poly[j][1] > py) && px < (poly[j][0] - poly[i][0]) * (py - poly[i][1]) / (poly[j][1] - poly[i][1]) + poly[i][0]) in = !in;
            return in;
        };
        push_undo("street_oval");
        // the crossings inside go, with what came with them
        std::vector<std::int32_t> gone;
        for (const auto& o : edit_objects)
            if (inside(o.position.x, o.position.y))
                if (const auto* sc = sco::load_sco(o.sco_path); sc && std::count_if(sc->paths.begin(), sc->paths.end(), [](const auto& p) { return p.type == 0; }) >= 2) gone.push_back(o.id);
        for (std::size_t i = 0, n = gone.size(); i < n; ++i)
            for (const auto& o : edit_objects)
                if (o.varparent_id == gone[i]) gone.push_back(o.id);
        for (const auto id : gone) junc_remove_obj(id);
        // the streets end at the ring
        struct In {
            std::int32_t id;
            float a, b;
        };
        std::vector<In> cut;
        for (const auto& s : edit_splines) {
            if (std::fabs(s.position.x - x) > s.length + 70.f || std::fabs(s.position.y - y) > s.length + 70.f || !lc_has_cars(s)) continue;
            float a = -1.f, b = -1.f;
            for (float t = 0.f; t <= s.length; t += 0.25f) {
                const auto e = spline::evaluate_spline(s, t);
                if (std::fabs(e.z - z) > 3.f || !inside(e.x, e.y)) continue;
                if (a < 0.f) a = t;
                b = t;
            }
            if (a >= 0.f) cut.push_back({s.id, a, b});
        }
        for (const auto& c : cut) {
            const auto s = *st_find(c.id);
            const bool all0 = c.a < 1.f, all1 = c.b > s.length - 1.f;
            const auto p = spline::evaluate_spline(s, c.a), q = spline::evaluate_spline(s, c.b);
            st_cut(c.id, all0 ? 0.f : c.a, all1 ? s.length : c.b);
            if (!all0) st.make.emplace_back(p.x, p.y);
            if (!all1) st.make.emplace_back(q.x, q.y);
        }
        // streets whose crossing was taken away and that stop short of the ring: led to it
        for (auto s : ring) {
            s.sli_path = one;
            st_add(s);
        }
        std::vector<std::int32_t> ids;
        for (std::size_t i = edit_splines.size() - 4; i < edit_splines.size(); ++i) ids.push_back(edit_splines[i].id);
        for (std::size_t i = 0; i < 4; ++i)
            if (auto* s = st_find(ids[i])) {
                s->next_id = ids[(i + 1) % 4], s->prev_id = ids[(i + 3) % 4];
                upsert_transient_spline(*s);
            }
        st.waiting = true;
        st_done();
        st_say(st.make.empty() ? i18n::tr_lit("Rotonda ovalada puesta; ninguna calle llega a ella") : i18n::tr_lit("Rotonda ovalada puesta; se están haciendo las entradas..."));
    };

    // ---- up, down ----
    auto st_rise_clear = [&]() { // back to the streets as they were
        auto& r = st.rise;
        for (const auto id : r.objs) junc_remove_obj(id);
        r.objs.clear();
        std::unordered_set<std::int32_t> orig;
        for (const auto& c : r.chains)
            for (const auto& [s, dir] : c) orig.insert(s.id);
        for (const auto id : r.ids)
            if (!orig.count(id)) erase_spline_by_id(id);
        r.ids.clear();
        for (const auto& c : r.chains)
            for (const auto& [s, dir] : c)
                if (auto* q = st_find(s.id)) *q = s;
                else edit_splines.push_back(s), transient_splines.push_back(s);
    };
    auto st_rise_apply = [&](float high) {
        namespace i18n = omsi::ui::i18n;
        auto& r = st.rise;
        if (r.undo == 0) {
            push_undo("street_rise");
            r.undo = undo_stack.size();
        }
        st_rise_clear();
        r.done = high;
        float steep = 0.f, clear_road = 1e9f, clear_rail = 1e9f;
        std::string err;
        std::unordered_set<std::int32_t> own;
        for (const auto& c : r.chains)
            for (const auto& [s, dir] : c) own.insert(s.id);
        struct Spot {
            float x, y, z, yaw;
        };
        std::vector<Spot> posts;
        const auto rise_at = [](const street::Rise& p, float t) { return p.h0 + p.g0 * t + (p.g1 - p.g0) * t * t / (2.f * (std::max)(p.b - p.a, 0.01f)); };
        for (const auto& c : r.chains) {
            float total = 0.f;
            for (const auto& [s, dir] : c) total += s.length;
            const auto plan = std::fabs(high) < 0.05f ? std::vector<street::Rise>{{0.f, total, 0.f, 0.f, 0.f, 0.f}}
                                                      : street::rise_plan(total, high, r.ramp, r.at_start, r.at_end, high > 0.f ? 1.5f : 1.f);
            float from = 0.f, next_post = 9.f;
            for (const auto& [s, dir] : c) {
                const float L = s.length;
                std::vector<map::SplineInst> parts;
                for (const auto& p : plan) {
                    const float a = (std::max)(p.a, from), b = (std::min)(p.b, from + L);
                    if (b - a < 0.02f) continue;
                    const float ta = a - p.a, tb = b - p.a, pl = (std::max)(p.b - p.a, 0.01f);
                    const float ha = rise_at(p, ta), hb = rise_at(p, tb), ga = p.g0 + (p.g1 - p.g0) * ta / pl, gb = p.g0 + (p.g1 - p.g0) * tb / pl;
                    const float u = dir > 0 ? a - from : L - (b - from), v = dir > 0 ? b - from : L - (a - from);
                    auto q = street::piece(s, u, v);
                    const float h0 = dir > 0 ? ha : hb, h1 = dir > 0 ? hb : ha;
                    q.position.z += h0;
                    q.start_grad += (dir > 0 ? ga : -gb) * 100.f, q.end_grad += (dir > 0 ? gb : -ga) * 100.f;
                    q.delta_height += h1 - h0;
                    steep = (std::max)({steep, std::fabs(q.start_grad), std::fabs(q.end_grad)});
                    const float top = (std::max)(ha, hb), low = (std::min)(ha, hb);
                    using D = street::Deck;
                    D k = D::none;
                    if (top > 3.f) k = static_cast<D>(static_cast<int>(D::girder) + r.style);
                    else if (top > 0.3f) k = D::walls;
                    else if (low < -6.4f) k = D::tunnel;
                    else if (low < -0.3f) k = D::cutting;
                    if (const auto def = k == D::none ? nullptr : spline::load_sli_shared(s.sli_path)) {
                        const float deep = std::ceil(-low * 2.f) * 0.5f;
                        const auto f = street::write_variant(street::with_deck(*def, k, deep), s.sli_path, cfg.omsi_root,
                                                             k == D::cutting ? "trinchera" : k == D::tunnel ? "tunel" : k == D::walls ? "rampa" : "puente", err);
                        if (!f.empty()) q.sli_path = f;
                        if (k >= D::girder && k <= D::brick) st_mark(f, s.sli_path, kStDeck);
                    }
                    q.terrain_align = k == D::cutting ? 1 : k == D::none ? s.terrain_align : 0;
                    // what it passes over or under, and where a pillar can stand
                    const bool deck = k >= D::girder && k <= D::brick;
                    for (float t = a; t < b && (deck || low < -0.3f); t += 2.f) {
                        const auto e = spline::evaluate_spline(q, dir > 0 ? t - a : b - t);
                        bool free = true;
                        for (const auto& o : edit_splines) {
                            if (own.count(o.id) || std::fabs(o.position.x - e.x) > o.length + 15.f || std::fabs(o.position.y - e.y) > o.length + 15.f) continue;
                            const auto w = spline::evaluate_spline(o, (std::clamp)(street_along(o, e.x, e.y), 0.f, static_cast<float>(o.length)));
                            const float d = std::hypot(w.x - e.x, w.y - e.y);
                            float lo = 0.f, hi = 0.f;
                            if (d > 25.f || !street_span(o, lo, hi)) continue;
                            const bool rail = st_has_rails(o);
                            if (!rail && !lc_has_cars(o)) continue;
                            if (d < (std::max)(-lo, hi) + 1.2f) free = false;
                            if (d < 1.5f) (rail ? clear_rail : clear_road) = (std::min)(rail ? clear_rail : clear_road, std::fabs(e.z - w.z));
                        }
                        if (deck && r.pillars && free && t >= next_post) {
                            const float under = r.style == 0 ? 1.45f : r.style == 1 ? 0.5f : r.style == 2 ? 0.7f : 1.65f;
                            posts.push_back({e.x, e.y, e.z - under, e.heading_rad * 57.2957795f});
                            next_post = t + 18.f;
                        }
                    }
                    if (!deck) next_post = b + 6.f;
                    parts.push_back(q);
                }
                from += L;
                if (parts.empty()) continue;
                std::sort(parts.begin(), parts.end(), [&](const auto& p, const auto& q) { return street_along(s, p.position.x, p.position.y) < street_along(s, q.position.x, q.position.y); });
                auto* q = st_find(s.id);
                if (!q) continue;
                parts[0].id = s.id;
                *q = parts[0];
                st_redraw(*q);
                r.ids.push_back(s.id);
                std::int32_t last = s.id;
                for (std::size_t i = 1; i < parts.size(); ++i) {
                    const auto id = st_add(parts[i]);
                    st_kin(s.id, id);
                    if (auto *p = st_find(last), *n = st_find(id); p && n) p->next_id = id, n->prev_id = last, upsert_transient_spline(*p), upsert_transient_spline(*n);
                    r.ids.push_back(id);
                    last = id;
                }
                for (auto& o : edit_splines)
                    if (o.id == s.next_id && o.prev_id == s.id && last != s.id) o.prev_id = last, upsert_transient_spline(o);
            }
        }
        const auto pil = posts.empty() ? std::filesystem::path{} : street::pillar_sco(cfg.omsi_root);
        for (const auto& p : posts)
            if (const int id = st_put(pil, p.x, p.y, p.z, p.yaw)) r.objs.push_back(id);
        if (r.at_start && r.at_end) st_kin_fix(own); // (its ends are as they were)
        terrain_align_gpu_dirty = true;
        st_done();
        char b[320];
        std::snprintf(b, sizeof b, i18n::tr_lit("%+.1f m, pendiente máxima %.1f %%, %d columnas"), high, steep, static_cast<int>(posts.size()));
        r.said = b;
        if (steep > 8.5f) r.said += i18n::tr_lit("\nMuy empinada para un colectivo: alargá la rampa.");
        const auto tight = [&](float have, float need, const char* what) {
            if (have > 1e8f || have >= need) return;
            std::snprintf(b, sizeof b, what, have, need);
            r.said += b;
        };
        tight(clear_road, 6.8f, i18n::tr_lit("\nPoca luz con otra calle: %.1f m (hacen falta %.1f)."));
        tight(clear_rail, 7.6f, i18n::tr_lit("\nPoca luz con una vía: %.1f m (hacen falta %.1f)."));
        if (!err.empty()) r.said += "\n" + err;
    };
    auto st_rise_begin = [&]() {
        auto& r = st.rise;
        r.chains.clear();
        r.ids.clear(), r.objs.clear();
        r.undo = 0, r.done = 0.f;
        r.said.clear();
        for (const auto& c : st_chains()) {
            std::vector<std::pair<map::SplineInst, int>> v;
            for (const auto& [id, dir] : c) {
                auto s = *st_find(id);
                v.emplace_back(s, dir);
            }
            r.chains.push_back(std::move(v));
        }
        r.on = !r.chains.empty();
        if (!r.on) st_say(omsi::ui::i18n::tr_lit("Elegí una o más calles con carriles para autos."));
    };

    // ---- a line's route against the map ----
    auto st_line_find = [&]() {
        namespace zt = omsi::ui::zone_tool;
        const auto a = zt::earth_of({camera.target_x, camera.target_y});
        std::string ref;
        for (const char c : std::string(st.line))
            if (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-') ref += c;
        if (!a || ref.empty()) return st_say(a ? omsi::ui::i18n::tr_lit("Escribí el número de la línea.") : omsi::ui::i18n::tr_lit("El mapa no tiene coordenadas reales."));
        char q[400];
        std::snprintf(q, sizeof q, "[out:json][timeout:30];relation[type=route][route~\"^(bus|trolleybus|tram|minibus)$\"][ref~\"^%s[A-Z]?$\"](%.4f,%.4f,%.4f,%.4f);out tags;", ref.c_str(),
                      a->first - 0.1, a->second - 0.12, a->first + 0.1, a->second + 0.12);
        st.lines.clear();
        routegen::keep_answers_in(cfg.omsi_root / ".feditor" / "osm" / "busquedas");
        auto n = st.net_find = std::make_shared<StreetTools::Net>();
        std::thread([n, q = std::string(q)] {
            const auto t = routegen::overpass_quick(q, n->err);
            if (!t.empty() && !routegen::parse_osm_json(t, n->d)) n->err = "OpenStreetMap";
            n->done.store(true, std::memory_order_release);
        }).detach();
    };
    auto st_line_load = [&](std::int64_t rel) {
        auto n = st.net_line = std::make_shared<StreetTools::Net>();
        n->rel = rel;
        std::thread([n] {
            (void)routegen::fetch_relation(n->rel, n->d, n->err, nullptr);
            n->done.store(true, std::memory_order_release);
        }).detach();
    };
    auto st_line_compare = [&](StreetTools::Net& n) {
        namespace zt = omsi::ui::zone_tool;
        st.route.clear(), st.gaps.clear();
        st.route_ok = st.route_near = st.route_off = st.route_out = 0.f;
        const auto rel = n.d.rels.find(n.rel);
        if (rel == n.d.rels.end()) return st_say(n.err.empty() ? "OpenStreetMap" : n.err);
        zt::XY near_{camera.target_x, camera.target_y};
        StreetTools::Gap gap;
        for (const auto& m : rel->second.members) {
            if (m.type != 'w' || m.role.rfind("platform", 0) == 0 || m.role.rfind("stop", 0) == 0) continue;
            const auto w = n.d.ways.find(m.ref);
            if (w == n.d.ways.end()) continue;
            std::vector<StreetTools::Near> line;
            zt::XY last{};
            for (std::size_t i = 0; i < w->second.nodes.size(); ++i) {
                const auto nd = n.d.nodes.find(w->second.nodes[i]);
                if (nd == n.d.nodes.end()) continue;
                const auto p = zt::map_of(nd->second.lat, nd->second.lon, near_);
                if (!p) continue;
                near_ = *p;
                const float len = line.empty() ? 0.f : std::hypot(p->first - last.first, p->second - last.second);
                const int k = line.empty() ? 1 : (std::max)(1, static_cast<int>(std::ceil(len / 10.f)));
                for (int j = 1; j <= k; ++j) {
                    const float t = static_cast<float>(j) / static_cast<float>(k);
                    StreetTools::Near q;
                    q.x = line.empty() ? p->first : last.first + (p->first - last.first) * t;
                    q.y = line.empty() ? p->second : last.second + (p->second - last.second) * t;
                    q.here = sample_terrain_containing_xy(q.x, q.y).has_value();
                    if (q.here) {
                        StreetTools::Spot at;
                        q.z = *sample_terrain_containing_xy(q.x, q.y);
                        if (st_street_at(q.x, q.y, 40.f, at)) q.d = std::hypot(at.x - q.x, at.y - q.y), q.z = at.z;
                        // (inside a crossing there is no street, but its ends are close by)
                        if (q.d > 6.f)
                            for (const auto& o : lc.objs)
                                if (const auto it = lc.by_path.find(o.second); it != lc.by_path.end())
                                    for (const auto& ob : edit_objects)
                                        if (ob.id == o.first && std::hypot(ob.position.x - q.x, ob.position.y - q.y) < it->second.reach) q.d = 0.f;
                    }
                    const float step = len / static_cast<float>(k);
                    if (!q.here) st.route_out += step;
                    else if (q.d < 7.f) st.route_ok += step;
                    else if (q.d < 20.f) st.route_near += step;
                    else st.route_off += step;
                    if (q.here && q.d >= 20.f) {
                        if (gap.len == 0.f) gap.x = q.x, gap.y = q.y;
                        gap.len += (std::max)(step, 0.01f);
                    } else if (gap.len > 0.f) {
                        if (gap.len > 15.f) st.gaps.push_back(gap);
                        gap = {};
                    }
                    line.push_back(q);
                }
                last = *p;
            }
            if (line.size() > 1) st.route.push_back(std::move(line));
        }
        if (gap.len > 15.f) st.gaps.push_back(gap);
        std::sort(st.gaps.begin(), st.gaps.end(), [](const auto& a, const auto& b) { return a.len > b.len; });
    };

    // ---- green wave ----
    auto st_wave = [&]() {
        namespace i18n = omsi::ui::i18n;
        const auto chains = st_chains();
        auto w = std::make_shared<StreetTools::Wave>();
        // the avenue's line: between the two ends that are farthest apart
        std::vector<std::array<float, 2>> e;
        for (const auto& c : chains)
            for (const auto& [id, dir] : c) {
                st_ends(*st_find(id), e);
                w->avenue.insert(id);
            }
        float ax = 0.f, ay = 0.f, bx = 0.f, by = 0.f, far_ = 0.f;
        for (const auto& p : e)
            for (const auto& q : e)
                if (const float d = std::hypot(p[0] - q[0], p[1] - q[1]); d > far_) far_ = d, ax = p[0], ay = p[1], bx = q[0], by = q[1];
        if (far_ < 30.f) return st_say(i18n::tr_lit("Elegí las calles de la avenida, de punta a punta (Ctrl+clic)."));
        const auto* first = st_find(chains.front().front().first);
        const float fh = first->heading_deg * 0.0174532925f;
        if ((bx - ax) * std::sin(fh) + (by - ay) * std::cos(fh) < 0.f) std::swap(ax, bx), std::swap(ay, by);
        struct At {
            float t, x, y;
            std::int32_t id;
            std::vector<std::int32_t> ids;
            std::shared_ptr<editor::JunctionParams> prm;
        };
        std::vector<At> v;
        for (const auto& o : edit_objects) {
            if (std::none_of(e.begin(), e.end(), [&](const auto& p) { return std::hypot(p[0] - o.position.x, p[1] - o.position.y) < 45.f; })) continue;
            At a{((o.position.x - ax) * (bx - ax) + (o.position.y - ay) * (by - ay)) / far_, o.position.x, o.position.y, o.id, {}, std::make_shared<editor::JunctionParams>()};
            if (const auto it = lc.by_path.find(omsi::path_utf8(o.sco_path)); it != lc.by_path.end()) a.ids = it->second.ids, *a.prm = it->second.prm;
            else {
                const auto* sc = sco::load_sco(o.sco_path);
                int lost = 0;
                if (!sc || sc->paths.size() < 2 || !junc_note_of(o, *a.prm, a.ids, lost) || lost > 0) continue;
            }
            if (!a.prm->signals.enabled || std::none_of(a.ids.begin(), a.ids.end(), [&](auto id) { return w->avenue.count(id) != 0; })) continue;
            v.push_back(std::move(a));
        }
        if (v.size() < 2) return st_say(i18n::tr_lit("Sobre esas calles no hay al menos dos cruces con semáforo hechos por Feditor."));
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.t < b.t; });
        float d = 0.f;
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (i) d += std::hypot(v[i].x - v[i - 1].x, v[i].y - v[i - 1].y);
            v[i].prm->quiet = true;
            v[i].prm->signals.manual.clear();
            v[i].prm->signals.by_axis = true; // (the avenue first, and all of them exactly as long)
            w->cycle = (std::max)(w->cycle, static_cast<float>(v[i].prm->signals.cycle_max));
            w->objs.push_back(v[i].id), w->ids.push_back(v[i].ids), w->prm.push_back(v[i].prm), w->packs.push_back(lc_pack(v[i].ids)), w->dist.push_back(d);
        }
        st.wave_job = w;
        st.wave_said = i18n::tr_lit("Calculando...");
        std::thread([w, root = cfg.omsi_root, speed = (std::max)(st.speed, 5.f) / 3.6f, how = st.wave]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            try {
                const std::size_t n = w->objs.size();
                std::vector<editor::JunctionResult> r(n);
                for (int pass = 0; pass < 2; ++pass) {
                    float most = w->cycle;
                    for (std::size_t i = 0; i < n; ++i) {
                        w->prm[i]->signals.cycle_max = w->cycle;
                        r[i] = editor::build_junction(w->packs[i], root, *w->prm[i]);
                        if (r[i].error.empty()) most = (std::max)(most, std::ceil(r[i].signals.cycle));
                    }
                    if (most <= w->cycle + 0.1f) break;
                    w->cycle = most; // (one of them needs longer: all of them take it)
                }
                const float C = w->cycle;
                const auto wrap = [&](float t) { return t - C * std::floor(t / C); };
                const auto apart = [&](float a, float b) {
                    const float q = wrap(a - b);
                    return (std::min)(q, C - q);
                };
                // each one's green for the avenue, its middle
                std::vector<float> mid(n, -1.f), len(n, 0.f);
                for (std::size_t i = 0; i < n; ++i)
                    for (const auto& l : r[i].signals.lights) {
                        if (l.kind != 0 || l.arm < 0 || static_cast<std::size_t>(l.arm) >= r[i].arms.size()) continue;
                        const auto& arm = r[i].arms[static_cast<std::size_t>(l.arm)];
                        if (!w->avenue.count(arm.spline_id) && std::none_of(arm.member_ids.begin(), arm.member_ids.end(), [&](auto id) { return w->avenue.count(id) != 0; })) continue;
                        for (const auto& [s, q] : editor::junction_greens(l, r[i].signals.cycle))
                            if (q > len[i]) len[i] = q, mid[i] = s + q * 0.5f;
                    }
                const float D = w->dist.back();
                const auto there = [&](std::size_t i) { return w->dist[i] / speed; };
                const auto back = [&](std::size_t i, float ph) { return (D - w->dist[i]) / speed + ph; };
                float best = -1e9f, phase = 0.f;
                for (float ph = 0.f; ph < C; ph += 0.5f) {
                    float worst = 1e9f;
                    for (std::size_t i = 0; i < n; ++i)
                        if (mid[i] >= 0.f) worst = (std::min)(worst, len[i] - (how == 2 ? apart(there(i), back(i, ph)) : 0.f));
                    if (worst > best) best = worst, phase = ph;
                    if (how != 2) break;
                }
                w->band = (std::max)(0.f, best);
                for (std::size_t i = 0; i < n; ++i) {
                    if (mid[i] < 0.f) continue;
                    float want = how == 1 ? back(i, 0.f) : there(i);
                    if (how == 2) { // half way between what each way asks for
                        float q = wrap(back(i, phase) - there(i));
                        if (q > C * 0.5f) q -= C;
                        want = there(i) + q * 0.5f;
                    }
                    const float shift = wrap(want - mid[i]);
                    auto& man = w->prm[i]->signals.manual;
                    for (const auto& l : r[i].signals.lights) {
                        if (l.arm < 0 || static_cast<std::size_t>(l.arm) >= r[i].arms.size()) continue;
                        editor::JunctionSignalManual m;
                        m.spline_id = r[i].arms[static_cast<std::size_t>(l.arm)].spline_id;
                        m.kind = l.kind;
                        for (const auto& [s, q] : editor::junction_greens(l, r[i].signals.cycle)) m.greens.push_back({wrap(s + shift), q});
                        man.push_back(std::move(m));
                    }
                    ++w->used;
                }
            } catch (const std::exception& e) {
                w->err = e.what();
            }
            w->done.store(true, std::memory_order_release);
        }).detach();
    };

    // ---- the mouths of the crossing in the creator: pulled along their street ----
    auto st_mouths = [&](auto& proj, const float* wvp, float fw, float fh, float sx, float sy) {
        if (!junc.active || !junc.have || !junc.gizmos || view_only || !junc.last.error.empty()) {
            st.mouth = -1;
            return;
        }
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const auto& io = ImGui::GetIO();
        for (std::size_t i = 0; i < junc.last.arms.size(); ++i) {
            const auto arm = junc.last.arms[i];
            if (arm.member_ids.size() > 1) continue; // (a road of several splines: not one end)
            auto* s = st_find(arm.spline_id);
            if (!s) continue;
            const auto e0 = spline::evaluate_spline(*s, 0.f), e1 = spline::evaluate_spline(*s, s->length);
            const bool start = std::hypot(e0.x - arm.mouth_x, e0.y - arm.mouth_y) < std::hypot(e1.x - arm.mouth_x, e1.y - arm.mouth_y);
            const auto& e = start ? e0 : e1;
            const bool mine = st.mouth == static_cast<int>(i);
            const float d = mine ? st.mouth_d : 0.f; // (> 0 further from the crossing)
            const float hx = e.x + arm.dir_x * (1.8f + d), hy = e.y + arm.dir_y * (1.8f + d);
            ImVec2 q{};
            if (!proj(hx, hy, e.z + 0.1f, q) || q.x < 0.f || q.y < 0.f || q.x > io.DisplaySize.x || q.y > io.DisplaySize.y) continue;
            char wn[32];
            std::snprintf(wn, sizeof wn, "##st_mouth%d", static_cast<int>(i));
            ImGui::SetNextWindowPos(ImVec2(q.x - 11.f, q.y - 11.f));
            ImGui::SetNextWindowSize(ImVec2(22.f, 22.f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(4.f, 4.f));
            ImGui::Begin(wn, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
            ImGui::InvisibleButton("h", ImVec2(22.f, 22.f));
            const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive(), end = ImGui::IsItemDeactivated();
            if (act) {
                float gx = 0.f, gy = 0.f;
                if (junc_ground_at(io.MousePos, e.z, wvp, fw, fh, sx, sy, gx, gy)) {
                    st.mouth = static_cast<int>(i);
                    st.mouth_d = (std::clamp)((gx - e.x) * arm.dir_x + (gy - e.y) * arm.dir_y - 1.8f, -30.f, s->length - 3.f);
                }
            }
            if (hov || act) ImGui::SetTooltip(omsi::ui::i18n::tr_lit("Boca del cruce: %+.1f m (arrastrá a lo largo de la calle)"), st.mouth == static_cast<int>(i) ? st.mouth_d : 0.f);
            ImGui::End();
            ImGui::PopStyleVar(2);
            dl->AddRectFilled(ImVec2(q.x - 7.f, q.y - 7.f), ImVec2(q.x + 7.f, q.y + 7.f), IM_COL32(110, 230, 140, 255), 3.f);
            dl->AddRect(ImVec2(q.x - 7.f, q.y - 7.f), ImVec2(q.x + 7.f, q.y + 7.f), IM_COL32(20, 20, 20, 255), 3.f, 0, 2.f);
            if (!end || !mine) continue;
            st.mouth = -1;
            if (std::fabs(d) < 0.1f) break;
            push_undo("crossing_mouth");
            auto n = *s;
            if (d > 0.f) n = start ? street::piece(*s, d, s->length) : street::piece(*s, 0.f, s->length - d);
            else if (!start) { // longer: the same bend and slope go on
                n.length += -d;
                if (s->is_spline_h || s->use_delta_height) n.delta_height += s->end_grad * 0.01f * -d;
            } else {
                const float h = s->heading_deg * 0.0174532925f, b = -d;
                if (std::fabs(s->radius) < 0.01f) n.position.x -= std::sin(h) * b, n.position.y -= std::cos(h) * b;
                else {
                    const float g = h - b / s->radius;
                    n.position.x -= s->radius * (std::cos(g) - std::cos(h)), n.position.y -= s->radius * (std::sin(h) - std::sin(g));
                    n.heading_deg = g * 57.2957795f;
                }
                n.position.z -= s->start_grad * 0.01f * b;
                n.length += b;
                if (s->is_spline_h || s->use_delta_height) n.delta_height += s->start_grad * 0.01f * b;
            }
            n.id = s->id;
            *s = n;
            st_redraw(*s);
            st_done();
            junc_generate(false, true);
            break;
        }
    };

#include "mod_street_more.inc.cpp"

    // ---- every frame ----
    auto st_tick = [&]() {
        namespace i18n = omsi::ui::i18n;
        if (st.act) { // (what a button of the panel asked for)
            const auto f = std::move(st.act);
            st.act = nullptr;
            if (!view_only && edit_mode == EditMode::None) f();
        }
        // (a crossing that gets other options is not taken meanwhile for one whose streets changed)
        if (!st.todo.empty()) lc.scan_t = glfwGetTime();
        // (an undo or a redo: other pieces of a cut street are there now)
        if (!st.kin.empty() && (st.kin_n != edit_splines.size() || st.kin_undo != undo_stack.size())) {
            st.kin_n = edit_splines.size(), st.kin_undo = undo_stack.size();
            st_kin_fix({});
        }
        // crossings to be made again, then those to be made
        if (!lc.job || lc.job->kind != 2) {
            if (!st.todo.empty()) {
                auto t = st.todo.front();
                st.todo.pop_front();
                if (lc.job) lc.job.reset(); // (only something to look at)
                if (t.x < 1e8f && std::none_of(edit_objects.begin(), edit_objects.end(), [&](const auto& o) { return o.id == t.obj; })) t.obj = st_cross(0, t.x, t.y, 4.f).obj;
                if (t.fresh) {
                    LiveCross::Entry e;
                    e.ids = t.ids, e.prm = *t.prm, e.simple = false;
                    const bool ok = lc_sig(e.ids, e.sig);
                    auto pack = lc_pack(e.ids);
                    if (ok && lc_start(2, 0, std::move(e), std::move(pack))) ++st.made;
                    else ++st.make_bad;
                } else if (t.obj == 0) ++st.redo_bad;
                for (const auto& o : edit_objects) {
                    if (o.id != t.obj) continue;
                    LiveCross::Entry e;
                    int lost = 0;
                    bool ok = true;
                    if (const auto it = lc.by_path.find(omsi::path_utf8(o.sco_path)); it != lc.by_path.end()) e = it->second;
                    else ok = junc_note_of(o, e.prm, e.ids, lost) && lost == 0 && e.ids.size() >= 2;
                    if (!t.ids.empty()) e.ids = t.ids;
                    if (t.prm) e.prm = *t.prm;
                    e.prm.quiet = true;
                    if (t.prm) e.simple = false; // (more than the few options of a one-click one)
                    if (ok) ok = lc_sig(e.ids, e.sig);
                    auto pack = lc_pack(e.ids);
                    if (ok && lc_start(2, o.id, std::move(e), std::move(pack))) ++st.redone;
                    else ++st.redo_bad;
                    break;
                }
            } else if (!st.make.empty()) {
                const auto [x, y] = st.make.front();
                st.make.pop_front();
                auto p = lc_plan(x, y);
                if (p.ok && lc_do_plan(std::move(p), false)) ++st.made;
                else ++st.make_bad;
            } else if (st.waiting) {
                st.waiting = false;
                char b[240];
                if (st.made + st.make_bad > 0) std::snprintf(b, sizeof b, i18n::tr_lit("%d cruces hechos, %d no se pudieron (hacelos con \"Cruces de un clic\")"), st.made, st.make_bad);
                else std::snprintf(b, sizeof b, i18n::tr_lit("%d cruces rehechos, %d sin poder (calles que ya no están)"), st.redone, st.redo_bad);
                st_say(b);
                st.redone = st.redo_bad = st.made = st.make_bad = 0;
            }
        }
        if (st.net_stops && st.net_stops->done.load(std::memory_order_acquire)) {
            const auto n = std::move(st.net_stops);
            st.net_stops.reset();
            st_put_osm_stops(*n);
        }
        if (st.net_find && st.net_find->done.load(std::memory_order_acquire)) {
            const auto n = std::move(st.net_find);
            st.net_find.reset();
            for (const auto& [id, r] : n->d.rels) {
                const auto& name = routegen::tag(r.tags, "name");
                st.lines.emplace_back(id, routegen::tag(r.tags, "ref") + "  " + (name.empty() ? routegen::tag(r.tags, "from") + " - " + routegen::tag(r.tags, "to") : name));
            }
            std::sort(st.lines.begin(), st.lines.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
            if (st.lines.empty()) st_say(n->err.empty() ? i18n::tr_lit("OpenStreetMap no tiene esa línea cerca de acá.") : n->err);
        }
        if (st.net_line && st.net_line->done.load(std::memory_order_acquire)) {
            const auto n = std::move(st.net_line);
            st.net_line.reset();
            st_line_compare(*n);
        }
        if (st.wave_job && st.wave_job->done.load(std::memory_order_acquire)) {
            const auto w = std::move(st.wave_job);
            st.wave_job.reset();
            st.wave_said = w->err;
            if (w->err.empty()) {
                push_undo("green_wave");
                for (std::size_t i = 0; i < w->objs.size(); ++i) st.todo.push_back({w->objs[i], w->prm[i]});
                st.waiting = true;
                char b[240];
                std::snprintf(b, sizeof b, i18n::tr_lit("%d semáforos, ciclo de %.0f s: %.0f s de verde de corrido a %.0f km/h"), w->used, w->cycle, w->band, st.speed);
                st.wave_said = b;
                if (w->band < 8.f) st.wave_said += i18n::tr_lit("\nEs poco: probá otra velocidad o una sola mano.");
            }
        }
        // under the ground: the terrain as a net (Shift+U)
        static bool u_was = false;
        const bool u = glfwGetKey(window, GLFW_KEY_U) == GLFW_PRESS && (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS);
        if (u && !u_was && !ImGui::GetIO().WantTextInput) {
            st.under = !st.under;
            st.under_n = 0;
            for (const auto& c : terrain_chunks)
                if (c.alive) renderer.set_chunk_wireframe(c.chunk, st.under);
            st_say(st.under ? i18n::tr_lit("Vista bajo tierra: el terreno se ve como una red (Mayús+U para volver)") : i18n::tr_lit("Vista normal"));
        }
        u_was = u;
        if (st.under && ++st.under_n % 15 == 0) // (tiles that come in later)
            for (const auto& c : terrain_chunks)
                if (c.alive) renderer.set_chunk_wireframe(c.chunk, true);
        // up and down with the keyboard
        auto& r = st.rise;
        if (r.on && r.undo != 0 && (undo_stack.size() != r.undo || undo_stack.back().action != "street_rise")) r.on = false; // (undone, or something else was done)
        if (r.on && st.open && !ImGui::GetIO().WantTextInput) {
            const float step = ImGui::GetIO().KeyShift ? 0.1f : 0.5f;
            if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) r.high += step, st_rise_apply(r.high);
            if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) r.high -= step, st_rise_apply(r.high);
        }
        if (!st.open && glfwGetTime() - st.panel_t > 0.5) st.pick = StreetTools::none; // (neither the window nor the panel's section is there)
        if (st.pick != StreetTools::draw) st.pts.clear();
        if (st.pick != StreetTools::walk) st.walk_from = false, st.sym_on = false;
        lc.pick = st.pick != StreetTools::none;
        // a test: OMSI_TEST_WALK=ax:ay:bx:by:kind;... after 25 s
        static bool walked = false;
        if (!walked && glfwGetTime() > 25.0) {
            walked = true;
            if (const char* v = std::getenv("OMSI_TEST_WALK")) {
                std::istringstream in(v);
                for (std::string one; std::getline(in, one, ';');)
                    if (std::sscanf(one.c_str(), "%f:%f:%f:%f:%d", &st.walk_o.ax, &st.walk_o.ay, &st.walk_o.bx, &st.walk_o.by, &st.walk_o.kind) == 5) {
                        if (st.walk_o.kind < 100) st_walk();
                        else { // 100 + what, as the panel would
                            st.sym.what = st.walk_o.kind - 100, st.sym.text = st.sym.what == 1 ? "40" : st.sym.what == 29 ? "^ CENTRO/> PLAYA" : "SLOW";
                            st.sym.wide = st.sym.what == 29 ? 2.4f : st.sym.what >= 20 && st.sym.what < 60 ? 0.7f : 2.f, st.sym.tall = st.sym.what == 29 ? 1.4f : st.sym.what >= 20 ? 0.7f : 3.f;
                            st_symbol();
                        }
                    }
            }
        }
    };

    auto st_view = [&]() {
        namespace i18n = omsi::ui::i18n;
        float fw = 1.f, fh = 1.f, sx = 1.f, sy = 1.f, wvp[16]{};
        junc_screen(fw, fh, wvp, sx, sy);
        auto proj = [&](float x, float y, float z, ImVec2& out) {
            float a = 0.f, b = 0.f;
            if (!world_to_screen(x, y, z, 0.f, 0.f, fw, fh, wvp, a, b)) return false;
            out = ImVec2(a * sx, b * sy);
            return true;
        };
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        st_mouths(proj, wvp, fw, fh, sx, sy);
        if (!dl || (!st.open && glfwGetTime() - st.panel_t > 0.3)) return;
        // the compared line
        for (const auto& l : st.route)
            for (std::size_t i = 1; i < l.size(); ++i) {
                ImVec2 a{}, b{};
                if (!l[i].here || !proj(l[i - 1].x, l[i - 1].y, l[i - 1].z + 0.6f, a) || !proj(l[i].x, l[i].y, l[i].z + 0.6f, b)) continue;
                dl->AddLine(a, b, l[i].d < 7.f ? IM_COL32(80, 220, 100, 230) : l[i].d < 20.f ? IM_COL32(255, 170, 40, 240) : IM_COL32(255, 60, 50, 255), 4.f);
            }
        // which way the picked row runs (a long road: looked up a few times a second)
        static std::vector<std::array<float, 4>> arrows;
        static double arrows_t = -10.0;
        if (glfwGetTime() - arrows_t > 0.2) {
            arrows_t = glfwGetTime();
            arrows.clear();
            if (group_sel_spl.size() <= 60)
                for (const auto& c : st_chains())
                    for (const auto& [id, dir] : c) {
                        const auto* s = st_find(id);
                        if (!s || arrows.size() > 200) break;
                        const auto e = spline::evaluate_spline(*s, s->length * 0.5f);
                        arrows.push_back({e.x, e.y, e.z, e.heading_rad + (dir > 0 ? 0.f : 3.14159265f)});
                    }
        }
        for (const auto& [x, y, z, h] : arrows) {
            ImVec2 a{}, b{};
            if (proj(x - std::sin(h) * 3.f, y - std::cos(h) * 3.f, z + 0.3f, a) && proj(x + std::sin(h) * 3.f, y + std::cos(h) * 3.f, z + 0.3f, b)) {
                dl->AddLine(a, b, IM_COL32(120, 230, 160, 255), 3.f);
                junc_arrow_head(dl, a, b, IM_COL32(120, 230, 160, 255));
            }
        }
        const bool lmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        const bool down = lmb && !st.lmb_was;
        st.lmb_was = lmb;
        if (st.pick == StreetTools::none || view_only || edit_mode != EditMode::None) return;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            if (st.pick == StreetTools::draw && !st.pts.empty()) st.pts.pop_back(); // (a corner back first)
            else if (st.pick == StreetTools::walk && st.walk_from) st.walk_from = false;
            else st.pick = StreetTools::none;
            return;
        }
        if (imgui_overlay.wants_capture_mouse() || panel.pointer_over_panel()) return;
        float mx = 0.f, my = 0.f;
        input::cursor_to_framebuffer(window, mx, my, fw, fh);
        const float keep = camera.ground_z;
        camera.ground_z = camera.target_z;
        const bool need_street = st.pick != StreetTools::blocks && st.pick != StreetTools::oval && st.pick != StreetTools::zone &&
                                 st.pick != StreetTools::median && st.pick != StreetTools::draw && st.pick != StreetTools::fork && st.pick != StreetTools::walk;
        st.spot = {};
        st.ground = false;
        for (int pass = 0; pass < 3; ++pass) { // (read again at the height found)
            const auto hit = camera.hit_ground_xy(mx, my, fw, fh);
            if (!hit) break;
            st.ground = true;
            st.gx = hit->x, st.gy = hit->y;
            const float z = need_street && st_street_at(hit->x, hit->y, 22.f, st.spot) ? st.spot.z
                            : st.pick == StreetTools::walk ? st_top(hit->x, hit->y, sample_terrain_editor_xy(hit->x, hit->y) + 3.f) : sample_terrain_editor_xy(hit->x, hit->y);
            if (std::fabs(z - camera.ground_z) < 0.2f) break;
            camera.ground_z = z;
        }
        const float gz = camera.ground_z;
        camera.ground_z = keep;
        if (!st.ground) return;
        const auto ring = [&](float x, float y, float z, float r, ImU32 col) {
            ImVec2 last{};
            bool have = false;
            for (int i = 0; i <= 48; ++i) {
                const float a = 6.2831853f * static_cast<float>(i) / 48.f;
                ImVec2 q{};
                const bool ok = proj(x + std::cos(a) * r, y + std::sin(a) * r, z + 0.15f, q);
                if (ok && have) dl->AddLine(last, q, col, 2.5f);
                last = q, have = ok;
            }
        };
        const ImU32 col = IM_COL32(110, 230, 140, 255);
        const ImVec2 m = ImGui::GetMousePos();
        const char* what = i18n::tr_lit("Clic: poner acá  (Esc: dejar)");
        if (need_street) {
            const auto* s = st_find(st.spot.id);
            if (!s) return lc_label(dl, ImVec2(m.x, m.y - 24.f), i18n::tr_lit("Acercá el mouse a una calle"));
            float x = st.spot.x, y = st.spot.y, r = 2.f, len = 0.f;
            if (st.pick == StreetTools::bump) len = street::kBumpLength;
            if (st.pick == StreetTools::station) len = st.plat_len + 28.f;
            if (st.pick == StreetTools::level) len = 30.f;
            if (st.pick == StreetTools::dead) {
                const auto e = spline::evaluate_spline(*s, st.spot.along < s->length * 0.5f ? 0.f : static_cast<float>(s->length));
                x = e.x, y = e.y, r = st.circle ? st.radius : 3.f;
            }
            if (st.pick == StreetTools::drive || st.pick == StreetTools::stop) {
                const auto def = spline::load_sli_shared(s->sli_path);
                const auto c = street::carriageway(*def);
                const bool hi = (st.spot.side > 0) != static_cast<bool>(s->mirror);
                const auto e = spline::evaluate_spline(*s, st.spot.along, hi ? c.r + 1.f : c.l - 1.f, c.z);
                x = e.x, y = e.y;
                r = st.pick == StreetTools::drive ? st.drive_w * 0.5f : 1.f;
            }
            if (st.pick == StreetTools::bay) len = st.bay_in + st.bay_len + st.bay_out;
            if (st.pick == StreetTools::turn) { // the stretch by the crossing
                const float l = (std::min)(static_cast<float>(s->length), st.turn_taper + st.turn_len);
                const bool end = st.spot.along > s->length * 0.5f;
                street_tint(street::piece(*s, end ? s->length - l : 0.f, end ? static_cast<float>(s->length) : l), proj, dl);
                what = i18n::tr_lit("Clic: carril de giro en esta punta  (Esc: dejar)");
            } else if (st.pick == StreetTools::retype) {
                static std::int32_t was = 0; // (the road under the mouse, looked up when it changes)
                static double was_t = 0.0;
                static std::vector<std::int32_t> road;
                if (was != s->id || glfwGetTime() - was_t > 1.0) was = s->id, was_t = glfwGetTime(), road = st_run({s->id}, 1);
                for (const auto id : road)
                    if (const auto* q = st_find(id)) street_tint(*q, proj, dl);
                what = i18n::tr_lit("Clic: cambiar el tipo hasta los cruces  (Esc: dejar)");
            } else if (st.pick == StreetTools::stick) {
                street_tint(*s, proj, dl);
                what = i18n::tr_lit("Clic: pegarle la calle elegida de ese lado  (Esc: dejar)");
            } else if (st.pick == StreetTools::split) ring(x, y, st.spot.z, 1.f, col);
            else if (st.pick == StreetTools::bay && s->length > len) {
                const float a = (std::clamp)(st.spot.along - len * 0.5f, 0.f, s->length - len);
                street_tint(street::piece(*s, a, a + len), proj, dl);
                const auto def = spline::load_sli_shared(s->sli_path);
                const auto c = street::carriageway(*def);
                const bool hi = (st.spot.side > 0) != static_cast<bool>(s->mirror);
                const auto e = spline::evaluate_spline(*s, st.spot.along, hi ? c.r + st.bay_deep * 0.5f : c.l - st.bay_deep * 0.5f, c.z);
                ring(e.x, e.y, e.z, st.bay_deep * 0.5f, col); // (the side)
            } else if (len > 0.f && s->length > len) {
                const float a = (std::clamp)(st.spot.along - len * 0.5f, 0.f, s->length - len);
                street_tint(street::piece(*s, a, a + len), proj, dl);
            } else ring(x, y, st.spot.z, r, col);
        } else if (st.pick == StreetTools::fork) {
            const auto f = st_fork_plan(st.gx, st.gy);
            for (const auto& s : f.arms) street_tint(s, proj, dl);
            what = f.arms.empty() ? i18n::tr_lit("Acercá el mouse a la punta libre de una calle  (Esc: dejar)") : i18n::tr_lit("Clic: abrir la calle en dos  (Esc: dejar)");
        } else if (st.pick == StreetTools::median) {
            ring(st.gx, st.gy, gz, 9.f, col);
            what = i18n::tr_lit("Clic en un cruce: cantero entero, o sacarlo  (Esc: dejar)");
        } else if (st.pick == StreetTools::draw) {
            auto pts = st.pts;
            pts.push_back(st_draw_at(st.gx, st.gy, gz));
            for (const auto& p : pts) ring(p.x, p.y, p.z, p.on ? 2.2f : 1.f, p.on ? IM_COL32(255, 205, 90, 255) : col);
            for (std::size_t i = 1; i < pts.size(); ++i) {
                ImVec2 a{}, b{};
                if (proj(pts[i - 1].x, pts[i - 1].y, pts[i - 1].z + 0.2f, a) && proj(pts[i].x, pts[i].y, pts[i].z + 0.2f, b)) dl->AddLine(a, b, IM_COL32(110, 230, 140, 130), 1.5f);
            }
            for (const auto& v : st_draw_rows(pts))
                for (const auto& s : v) street_tint(s, proj, dl);
            what = st.pts.empty() ? i18n::tr_lit("Clic: dónde empieza  (Esc: dejar)")
                   : pts.size() < st_draw_points() ? i18n::tr_lit("Clic: la esquina  (Esc: un punto atrás)") : i18n::tr_lit("Clic: dónde termina  (Esc: un punto atrás)");
        } else if (st.pick == StreetTools::walk) {
            ring(st.gx, st.gy, gz, 0.4f, col);
            if (st.sym_on) what = !st.walk_from ? i18n::tr_lit("Clic: dónde va  (Esc: dejar)") : i18n::tr_lit("Clic: hacia dónde mira, o dónde termina  (Esc: dejar)");
            else what = st.walk_from ? i18n::tr_lit("Clic: la otra vereda  (Esc: dejar)") : i18n::tr_lit("Clic: la vereda de donde sale  (Esc: dejar)");
            if (st.walk_from) {
                const auto& w = st.walk_o;
                const float wide = st.sym_on ? st.sym.wide : w.wide;
                const float L = (std::max)(0.1f, std::hypot(st.gx - w.ax, st.gy - w.ay)), rx = (st.gy - w.ay) / L * wide * 0.5f, ry = -(st.gx - w.ax) / L * wide * 0.5f;
                ring(w.ax, w.ay, gz, 0.4f, col);
                for (const float s : {-1.f, 1.f}) {
                    ImVec2 a{}, b{};
                    if (proj(w.ax + rx * s, w.ay + ry * s, gz + 0.1f, a) && proj(st.gx + rx * s, st.gy + ry * s, gz + 0.1f, b)) dl->AddLine(a, b, col, 2.5f);
                }
            }
        } else if (st.pick == StreetTools::zone) {
            ring(st.gx, st.gy, gz, st.zone_r, col);
            what = i18n::tr_lit("Clic: rehacer los cruces de adentro  (Esc: dejar)");
        } else if (st.pick == StreetTools::oval) {
            for (const auto& s : st_oval_splines(st.gx, st.gy, gz)) {
                ImVec2 last{};
                bool have = false;
                for (int i = 0; i <= 12; ++i) {
                    const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(i) / 12.f);
                    ImVec2 q{};
                    const bool ok = proj(e.x, e.y, e.z + 0.2f, q);
                    if (ok && have) dl->AddLine(last, q, col, 3.f);
                    last = q, have = ok;
                }
            }
        } else {
            const float t = st.bturn * 0.0174532925f, W = st.bw * static_cast<float>(st.bx), H = st.bh * static_cast<float>(st.by);
            const auto line = [&](float u0, float v0, float u1, float v1) {
                const auto p = [&](float u, float v, ImVec2& q) { return proj(st.gx + u * std::cos(t) + v * std::sin(t), st.gy + v * std::cos(t) - u * std::sin(t), gz + 0.2f, q); };
                ImVec2 a{}, b{};
                if (p(u0, v0, a) && p(u1, v1, b)) dl->AddLine(a, b, col, 2.5f);
            };
            for (int i = 0; i <= st.bx; ++i) line(-W / 2 + st.bw * static_cast<float>(i), -H / 2, -W / 2 + st.bw * static_cast<float>(i), H / 2);
            for (int j = 0; j <= st.by; ++j) line(-W / 2, -H / 2 + st.bh * static_cast<float>(j), W / 2, -H / 2 + st.bh * static_cast<float>(j));
        }
        lc_label(dl, ImVec2(m.x, m.y - 24.f), what);
        if (!down || !st.todo.empty() || !st.make.empty()) return;
        const auto at = st.spot;
        switch (st.pick) {
        case StreetTools::bump: st_bump(at); break;
        case StreetTools::dead: st_dead_end(at); break;
        case StreetTools::drive: st_drive(at); break;
        case StreetTools::level: st_level(at); break;
        case StreetTools::station: st_station(at); break;
        case StreetTools::bay: st_bay(at); break;
        case StreetTools::turn: st_turn_lane(at); break;
        case StreetTools::split: st_split(at); break;
        case StreetTools::fork: st_fork(st.gx, st.gy); break;
        case StreetTools::stick:
            st_stick(at);
            st.pick = StreetTools::none;
            break;
        case StreetTools::median: st_median(st.gx, st.gy); break;
        case StreetTools::walk:
            if (!st.walk_from) st.walk_o.ax = st.gx, st.walk_o.ay = st.gy;
            else st.walk_o.bx = st.gx, st.walk_o.by = st.gy, st.sym_on ? st_symbol() : st_walk();
            st.walk_from = !st.walk_from;
            break;
        case StreetTools::retype: st_retype(st_run({at.id}, 1), st_kind()); break;
        case StreetTools::draw:
            st.pts.push_back(st_draw_at(st.gx, st.gy, gz));
            if (st.pts.size() >= st_draw_points()) st_draw_lay();
            break;
        case StreetTools::stop:
            push_undo("street_stop");
            if (st_stop_at(at, st.stop_kind, st.stop_name[0] ? st.stop_name : i18n::tr_lit("Parada"))) st_done(), st_say(i18n::tr_lit("Parada puesta, con lugar para que espere la gente"));
            break;
        case StreetTools::blocks:
            st_blocks(st.gx, st.gy);
            st.pick = StreetTools::none;
            break;
        case StreetTools::oval:
            st_oval(st.gx, st.gy);
            st.pick = StreetTools::none;
            break;
        case StreetTools::zone: {
            push_undo("redo_crossings");
            const int n = st_redo_at(st.gx, st.gy, st.zone_r, true);
            st_say(n ? std::to_string(n) + i18n::tr_lit(" cruces: se están rehaciendo...") : i18n::tr_lit("Ahí no hay cruces hechos por Feditor."));
            break;
        }
        default: break;
        }
    };

    auto st_draw = [&]() {
        namespace i18n = omsi::ui::i18n;
        if (!st.open) return;
        ImGui::SetNextWindowSize(ImVec2(430.f, 640.f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin((std::string(i18n::tr_lit("Herramientas de calle")) + "###street_tools").c_str(), &st.open, ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        const auto which = row_splines();
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        namespace dm = omsi::ui::demo;
        using D = dm::Id; // (each option with its picture; the mouse on it shows what it does, moving)
        const auto pick = [&](D id, const char* text, int k, const char* tip = nullptr) { // press, then click on the map
            const bool on = st.pick == k;
            if (dm::button(id, text, ImVec2(-FLT_MIN, 28.f), tip, on)) st.pick = on ? static_cast<int>(StreetTools::none) : k;
        };
        const auto pick_two = [&](D id, const char* text, bool sym, const char* tip) { // the two clicks of a way over, or of a mark
            const bool on = st.pick == StreetTools::walk && st.sym_on == sym;
            if (dm::button(id, text, ImVec2(-FLT_MIN, 28.f), tip, on)) st.pick = on ? StreetTools::none : StreetTools::walk, st.sym_on = sym, st.walk_from = false;
        };
        // two buttons to a row
        const auto left = [&](D id, const char* text, const char* tip = nullptr) { return dm::button(id, text, ImVec2(half, 0.f), tip); };
        const auto right = [&](D id, const char* text, const char* tip = nullptr) {
            ImGui::SameLine();
            return dm::button(id, text, ImVec2(-FLT_MIN, 0.f), tip);
        };
        const auto wide = [&](D id, const char* text, const char* tip = nullptr) { return dm::button(id, text, ImVec2(-FLT_MIN, 0.f), tip); };
        const auto tip = [&](const char* t) {
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", t);
        };
        ImGui::BeginDisabled(view_only || edit_mode != EditMode::None);
        ImGui::PushItemWidth(170.f);
        if (which.empty()) ImGui::TextWrapped("%s", i18n::tr_lit("Elegí calles en el mapa (Ctrl+clic para varias). La flecha verde es el sentido de la fila."));
        else ImGui::Text(i18n::tr_lit("%d calles elegidas"), static_cast<int>(which.size()));
        ImGui::TextUnformatted(i18n::tr_lit("Alcance"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        st_scope_combo();
        ImGui::Separator();
        ImGui::BeginDisabled(st.rise.on);
        if (dm::header(D::TwoWay, i18n::tr_lit("Sentido y carriles"), ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::BeginDisabled(which.empty());
            if (left(D::OneWay, i18n::tr_lit("Mano única"), i18n::tr_lit("Todos los carriles en el sentido de la flecha verde."))) st_ways(0);
            if (right(D::WayBack, i18n::tr_lit("Mano al revés"))) st_ways(1);
            if (wide(D::TwoWay, i18n::tr_lit("Doble mano"))) st_ways(2);
            if (left(D::LaneMoreL, i18n::tr_lit("+ carril izquierda"))) st_lane(true, -1);
            if (right(D::LaneMoreR, i18n::tr_lit("+ carril derecha"))) st_lane(true, 1);
            if (left(D::LaneLessL, i18n::tr_lit("- carril izquierda"))) st_lane(false, -1);
            if (right(D::LaneLessR, i18n::tr_lit("- carril derecha"))) st_lane(false, 1);
            ImGui::EndDisabled();
            dm::check(D::Smooth, i18n::tr_lit("Transición suave de ancho"), &st.smooth,
                      i18n::tr_lit("Donde la calle sigue en otra más angosta o más ancha, el ancho cambia de a poco."));
            if (st.smooth) ImGui::SliderFloat(i18n::tr_lit("Largo de la transición"), &st.taper, 8.f, 80.f, "%.0f m");
        }
        if (dm::header(D::CopyKind, i18n::tr_lit("Tipo y forma"))) {
            const auto kind = st_kind();
            ImGui::TextWrapped("%s", kind.empty() ? i18n::tr_lit("Copiá el tipo de una calle o elegí un .sli en el catálogo.") : omsi::path_utf8(kind.stem()).c_str());
            ImGui::BeginDisabled(which.empty());
            if (left(D::CopyKind, i18n::tr_lit("Copiar el de la elegida"))) st.kind = edit_splines[static_cast<std::size_t>(which.front())].sli_path;
            ImGui::BeginDisabled(kind.empty());
            if (right(D::PutKind, i18n::tr_lit("Ponerlo en las elegidas"))) {
                std::vector<std::int32_t> ids;
                for (const int i : st_scope()) ids.push_back(edit_splines[static_cast<std::size_t>(i)].id);
                st_retype(ids, kind);
            }
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            ImGui::BeginDisabled(kind.empty());
            pick(D::ClickKind, i18n::tr_lit("Cambiar con un clic, de cruce a cruce"), StreetTools::retype);
            ImGui::EndDisabled();
            if (!st.kind.empty() && ImGui::Button(i18n::tr_lit("Olvidar el copiado (usar el del catálogo)"), ImVec2(-FLT_MIN, 0.f))) st.kind.clear();
            ImGui::BeginDisabled(which.empty());
            if (left(D::Straighten, i18n::tr_lit("Enderezar"))) st_shape(0);
            if (right(D::EvenGrade, i18n::tr_lit("Pendiente pareja"))) st_shape(1);
            if (left(D::OnGround, i18n::tr_lit("Apoyar en el terreno"))) st_shape(2);
            if (right(D::Reverse, i18n::tr_lit("Dar vuelta"))) st_reverse();
            if (left(D::Join, i18n::tr_lit("Unir tramos iguales"))) st_join();
            if (right(D::WholeRoad, i18n::tr_lit("Elegir la calle entera"))) st_pick_road();
            ImGui::EndDisabled();
            pick(D::CutClick, i18n::tr_lit("Cortar en dos con un clic"), StreetTools::split);
        }
        if (dm::header(D::Bay, i18n::tr_lit("Dársena, carril de giro y cantero"))) {
            ImGui::SliderFloat(i18n::tr_lit("Largo para parar"), &st.bay_len, 4.f, 80.f, "%.0f m");
            ImGui::SliderFloat(i18n::tr_lit("Hondo"), &st.bay_deep, 1.5f, 6.f, "%.1f m");
            ImGui::SliderFloat(i18n::tr_lit("Entrada"), &st.bay_in, 5.f, 60.f, "%.0f m");
            ImGui::SliderFloat(i18n::tr_lit("Salida"), &st.bay_out, 5.f, 60.f, "%.0f m");
            dm::check(D::Stop, i18n::tr_lit("Con parada (nombre y modelo, en Paradas)"), &st.bay_stop);
            pick(D::Bay, i18n::tr_lit("Poner una dársena"), StreetTools::bay,
                 i18n::tr_lit("Del lado del mouse. La vereda se angosta hasta 1,5 m y lo que falta sale hacia afuera. Los autos no entran."));
            ImGui::Separator();
            ImGui::SliderFloat(i18n::tr_lit("Largo del carril de giro"), &st.turn_len, 8.f, 150.f, "%.0f m");
            ImGui::SliderFloat(i18n::tr_lit("Ensanche"), &st.turn_taper, 8.f, 100.f, "%.0f m");
            const char* ways[] = {i18n::tr_lit("Para cruzar la otra mano"), i18n::tr_lit("Para doblar del lado del cordón")};
            int way = st.turn_kerb ? 1 : 0;
            if (ImGui::Combo(i18n::tr_lit("Giro"), &way, ways, 2)) st.turn_kerb = way == 1;
            pick(D::TurnLane, i18n::tr_lit("Carril de giro en una punta"), StreetTools::turn);
            ImGui::Separator();
            pick(D::MedianThrough, i18n::tr_lit("Cantero entero por un cruce (o sacarlo)"), StreetTools::median,
                 i18n::tr_lit("La avenida sigue derecho y las laterales sólo doblan hacia su mano. Si después movés la avenida, sacalo y ponelo de nuevo."));
        }
        if (dm::header(D::Zebra, i18n::tr_lit("Cruces"))) {
            ImGui::SliderFloat(i18n::tr_lit("Radio de la zona"), &st.zone_r, 20.f, 400.f, "%.0f m");
            pick(D::Zone, i18n::tr_lit("Rehacer los cruces de una zona"), StreetTools::zone,
                 i18n::tr_lit("Vuelve a hacer cada cruce con sus mismas opciones y sus calles como están ahora. Sirve también para los del mapa generado."));
            dm::check(D::Zone, i18n::tr_lit("Rehacer los cruces de las calles que cambio"), &st.redo);
            ImGui::TextWrapped("%s", i18n::tr_lit("Para mover esquinas y bocas a mano: elegí el cruce y \"Editar cruce\". Los puntos rosas son las esquinas; los cuadrados verdes, las bocas."));
        }
        if (st.go == 2) ImGui::SetNextItemOpen(true), ImGui::SetScrollHereY(0.f), st.go = 0;
        if (dm::header(D::WalkBars, i18n::tr_lit("Senda de vereda a vereda"))) {
            auto& w = st.walk_o;
            const char* kinds[] = {i18n::tr_lit("Franjas blancas"), i18n::tr_lit("Franjas sobre una meseta"), i18n::tr_lit("Dos filas de puntos (británica)"), i18n::tr_lit("Sólo las bajadas"), i18n::tr_lit("Lomo de burro largo"), i18n::tr_lit("Lomo corto y redondo"),
                                   i18n::tr_lit("Reductor de goma con postes"), i18n::tr_lit("Tachas amarillas"), i18n::tr_lit("Paso de agua")};
            static constexpr D walk_ids[9] = {D::WalkBars, D::WalkRaised, D::WalkDots, D::WalkDrops, D::HumpLong, D::Hump, D::HumpRubber, D::Studs, D::Ditch};
            const char* dots[] = {i18n::tr_lit("Sin baldosa táctil"), i18n::tr_lit("Baldosa táctil amarilla"), i18n::tr_lit("Baldosa táctil beige"), i18n::tr_lit("Baldosa táctil roja")};
            if (dm::combo(D::WalkBars, i18n::tr_lit("Tipo##walk"), &w.kind, kinds, walk_ids, 9)) {
                static const float wide[9] = {3.f, 3.f, 3.f, 3.f, 3.f, 0.9f, 0.5f, 1.2f, 2.f};
                w.wide = wide[w.kind];
                w.high = w.kind == 6 || w.kind == 8 ? 0.05f : 0.07f;
            }
            ImGui::SliderFloat(i18n::tr_lit("Ancho##walk"), &w.wide, 0.4f, 8.f, "%.1f m");
            if (w.kind == 8 || (w.kind >= 4 && w.kind <= 6)) {
                float cm = w.high * 100.f;
                if (ImGui::SliderFloat(w.kind == 8 ? i18n::tr_lit("Hondo##walk") : i18n::tr_lit("Alto##walk"), &cm, 2.f, 15.f, "%.0f cm")) w.high = cm * 0.01f;
            }
            ImGui::BeginDisabled(w.kind >= 4);
            dm::check(D::DropKerb, i18n::tr_lit("Bajar el cordón"), &w.drop,
                      i18n::tr_lit("La bajada se ve en lugar del cordón que hay. No cambia ningún archivo de la calle ni del cruce."));
            if (w.drop) ImGui::SliderFloat(i18n::tr_lit("Largo de la bajada"), &w.deep, 0.6f, 3.f, "%.1f m");
            ImGui::Combo("##dots", &w.blisters, dots, 4);
            ImGui::EndDisabled();
            dm::check(D::WalkDrops, i18n::tr_lit("Con la textura de esa vereda"), &st.walk_own);
            pick_two(walk_ids[w.kind], i18n::tr_lit("Marcar las dos veredas"), false,
                     i18n::tr_lit("Un clic en cada vereda. Se adapta a lo que haya abajo: calles distintas, cruces, objetos o terreno."));
            ImGui::BeginDisabled(!st.walk_have || undo_stack.empty() || undo_stack.back().action != "street_walk");
            if (ImGui::Button(i18n::tr_lit("Rehacer la última con estas medidas"), ImVec2(-FLT_MIN, 0.f))) st.act = [&]() { apply_editor_snapshot_safe(undo_stack.back()), pop_undo("street_walk_redo"); st_walk(); };
            ImGui::EndDisabled();
        }
        if (dm::header(D::Mark, i18n::tr_lit("Marcas, carteles, rejas e isletas"))) {
            struct Kind {
                const char* name;
                int what;
                float wide, tall;
                const char* text; // null: none
            };
            static const Kind kinds[] = {{"Texto pintado", routegen::mark_text, 1.9f, 2.2f, "SLOW"}, {"Límite pintado", routegen::mark_limit, 1.6f, 3.6f, "20"},
                                         {"Flecha adelante", routegen::mark_ahead, 1.6f, 5.f, nullptr}, {"Flecha a la izquierda", routegen::mark_left, 1.8f, 5.f, nullptr},
                                         {"Flecha a la derecha", routegen::mark_right, 1.8f, 5.f, nullptr}, {"Adelante e izquierda", routegen::mark_ahead_left, 1.8f, 5.f, nullptr},
                                         {"Adelante y derecha", routegen::mark_ahead_right, 1.8f, 5.f, nullptr}, {"Triángulo blanco", routegen::mark_triangle, 1.2f, 1.8f, nullptr},
                                         {"Zona rayada", routegen::mark_hatch, 2.f, 8.f, nullptr}, {"Cartel de límite", routegen::board_limit, 0.64f, 0.64f, "30"},
                                         {"Cartel de límite (EE. UU.)", routegen::board_plate, 0.6f, 0.76f, "35"}, {"Cartel: paso por la izquierda", routegen::board_keep_left, 0.6f, 0.6f, nullptr},
                                         {"Cartel: paso por la derecha", routegen::board_keep_right, 0.6f, 0.6f, nullptr}, {"Cartel de lomo", routegen::board_hump, 0.75f, 0.66f, nullptr},
                                         {"Cartel de peatones", routegen::board_people, 0.75f, 0.66f, nullptr}, {"Ceda el paso", routegen::board_give_way, 0.75f, 0.66f, nullptr},
                                         {"Pare", routegen::board_stop, 0.75f, 0.75f, "STOP"}, {"Prohibido entrar", routegen::board_no_entry, 0.6f, 0.6f, nullptr},
                                         {"Cartel de destinos", routegen::board_places, 2.4f, 1.4f, "^ CENTRO/> PLAYA"}, {"Isleta con balizas", street::symbol_island, 1.8f, 1.f, nullptr},
                                         {"Reja peatonal", street::symbol_rail, 0.2f, 1.1f, nullptr}};
            auto& w = st.sym;
            const auto& now = kinds[st.sym_kind];
            if (ImGui::BeginCombo("##symbol", i18n::tr_lit(now.name))) {
                for (int i = 0; i < static_cast<int>(std::size(kinds)); ++i)
                    if (ImGui::Selectable(i18n::tr_lit(kinds[i].name), i == st.sym_kind)) {
                        st.sym_kind = i, w.what = kinds[i].what, w.wide = kinds[i].wide, w.tall = kinds[i].tall;
                        if (kinds[i].text) std::snprintf(st.sym_text, sizeof(st.sym_text), "%s", kinds[i].text);
                    }
                ImGui::EndCombo();
            }
            if (kinds[st.sym_kind].text) {
                ImGui::InputText(i18n::tr_lit("Texto##symbol"), st.sym_text, sizeof(st.sym_text));
                tip(i18n::tr_lit("La barra / empieza otro renglón. Los signos < ^ > son flechas."));
            }
            w.text = kinds[st.sym_kind].text ? st.sym_text : "";
            if (w.what != street::symbol_rail) ImGui::SliderFloat(i18n::tr_lit("Ancho##walk"), &w.wide, 0.3f, 8.f, "%.1f m");
            if (w.what < street::symbol_island) ImGui::SliderFloat(w.what < routegen::mark_count ? i18n::tr_lit("Largo##symbol") : i18n::tr_lit("Alto##symbol"), &w.tall, 0.3f, 12.f, "%.1f m");
            if (w.what == street::symbol_island) dm::check(D::Refuge, i18n::tr_lit("Se maneja por la izquierda##symbol"), &w.left);
            if (w.what < routegen::mark_count && w.what != routegen::mark_hatch) dm::check(D::Mark, i18n::tr_lit("Acomodarlo en la calle, lejos del cordón"), &w.on_street);
            pick_two(w.what < routegen::mark_count ? D::Mark : w.what == street::symbol_rail ? D::Rail : D::Sign, i18n::tr_lit("Ponerlo en el mapa"), true,
                     i18n::tr_lit("Dos clics: dónde va y hacia dónde. La pintura toma la forma de lo que haya abajo: calles, cruces, objetos o terreno."));
        }
        if (dm::header(D::Hump, i18n::tr_lit("Lomos, finales y entradas"))) {
            const char* kinds[] = {i18n::tr_lit("Lomo de burro"), i18n::tr_lit("Cruce peatonal elevado"), i18n::tr_lit("Badén")};
            static constexpr D bump_ids[3] = {D::Hump, D::WalkRaised, D::Ditch};
            dm::combo(D::Hump, i18n::tr_lit("Tipo"), &st.bump_kind, kinds, bump_ids, 3);
            ImGui::SliderFloat(i18n::tr_lit("Alto"), &st.bump_cm, 3.f, 12.f, "%.0f cm");
            pick(D::Hump, i18n::tr_lit("Poner lomo o badén"), StreetTools::bump);
            dm::check(D::DeadEnd, i18n::tr_lit("Con círculo para dar la vuelta"), &st.circle);
            if (st.circle) ImGui::SliderFloat(i18n::tr_lit("Radio"), &st.radius, 5.f, 20.f, "%.1f m");
            pick(D::DeadEnd, i18n::tr_lit("Calle sin salida: terminar una punta"), StreetTools::dead);
            ImGui::SliderFloat(i18n::tr_lit("Ancho de la entrada"), &st.drive_w, 2.5f, 10.f, "%.1f m");
            pick(D::Drive, i18n::tr_lit("Entrada de garaje"), StreetTools::drive);
        }
        if (dm::header(D::Level, i18n::tr_lit("Paso a nivel"))) {
            const char* kinds[] = {i18n::tr_lit("Medias barreras"), i18n::tr_lit("Barreras enteras"), i18n::tr_lit("Luces y campana"), i18n::tr_lit("Sólo la cruz")};
            ImGui::Combo(i18n::tr_lit("Señales"), &st.level_kind, kinds, 4);
            if (st.level_kind != 3) {
                ImGui::SliderFloat(i18n::tr_lit("El tren avisa a"), &st.ask, 200.f, 1500.f, "%.0f m");
                ImGui::SliderFloat(i18n::tr_lit("Aviso antes de bajar"), &st.warn, 3.f, 15.f, "%.0f s");
            }
            pick(D::Level, i18n::tr_lit("Hacer el paso donde una vía corta la calle"), StreetTools::level);
        }
        const char* colours[] = {i18n::tr_lit("Amarillo"), i18n::tr_lit("Azul"), i18n::tr_lit("Rojo"), i18n::tr_lit("Verde"), i18n::tr_lit("Blanco")};
        if (dm::header(D::Metrobus, i18n::tr_lit("Metrobús"))) {
            ImGui::BeginDisabled(which.empty());
            if (left(D::Metrobus, i18n::tr_lit("Pasar a Metrobús"), i18n::tr_lit("Los carriles del medio quedan para colectivos, con cordón y SOLO BUS. Si la avenida es angosta se le agrega un carril por lado."))) st_metrobus(true);
            if (right(D::Metrobus, i18n::tr_lit("Sacar el Metrobús"))) st_metrobus(false);
            ImGui::EndDisabled();
            ImGui::SliderFloat(i18n::tr_lit("Ancho del andén"), &st.plat, 2.f, 4.f, "%.1f m");
            ImGui::SliderFloat(i18n::tr_lit("Largo del andén"), &st.plat_len, 18.f, 80.f, "%.0f m");
            ImGui::InputText(i18n::tr_lit("Nombre##bus"), st.stop_name, sizeof st.stop_name);
            ImGui::Combo(i18n::tr_lit("Color##bus"), &st.colour, colours, 5);
            pick(D::Station, i18n::tr_lit("Poner una estación"), StreetTools::station);
            dm::check(D::BusLight, i18n::tr_lit("Con semáforo propio en los cruces"), &st.bus_light,
                      i18n::tr_lit("Barras blancas para los colectivos: nunca salen junto con los autos que doblan cruzando el Metrobús. Sólo en cruces con semáforo."));
            ImGui::BeginDisabled(which.empty());
            for (const bool on : {true, false}) {
                if (ImGui::Button(on ? i18n::tr_lit("Ponerlo en sus cruces") : i18n::tr_lit("Sacarlo"), ImVec2(on ? half : -FLT_MIN, 0.f))) {
                    push_undo("bus_lights");
                    const int n = st_bus_lights(on);
                    st_say(n ? std::to_string(n) + i18n::tr_lit(" cruces: se están rehaciendo...") : i18n::tr_lit("En esas calles no hay cruces con semáforo para cambiar."));
                }
                if (on) ImGui::SameLine();
            }
            ImGui::EndDisabled();
        }
        if (dm::header(D::Stop, i18n::tr_lit("Paradas"))) {
            const char* kinds[] = {i18n::tr_lit("Poste"), i18n::tr_lit("Refugio")};
            ImGui::Combo(i18n::tr_lit("Modelo"), &st.stop_kind, kinds, 2);
            ImGui::Combo(i18n::tr_lit("Color"), &st.colour, colours, 5);
            ImGui::InputText(i18n::tr_lit("Nombre"), st.stop_name, sizeof st.stop_name);
            pick(D::Stop, i18n::tr_lit("Poner una parada"), StreetTools::stop);
            ImGui::BeginDisabled(st.net_stops != nullptr);
            if (wide(D::OsmStops, st.net_stops ? i18n::tr_lit("Buscando...") : i18n::tr_lit("Traer las de OpenStreetMap (700 m alrededor)"))) st_find_stops();
            ImGui::EndDisabled();
        }
        if (dm::header(D::LampRow, i18n::tr_lit("Farolas y cables"))) {
            const char* kinds[] = {i18n::tr_lit("Farola de un brazo"), i18n::tr_lit("Farola de dos brazos"), i18n::tr_lit("Poste de madera con cables")};
            const char* sides[] = {i18n::tr_lit("Izquierda"), i18n::tr_lit("Derecha"), i18n::tr_lit("Los dos lados")};
            ImGui::Combo(i18n::tr_lit("Poste##lamp"), &st.lamp, kinds, 3);
            ImGui::Combo(i18n::tr_lit("Lado##lamp"), &st.lamp_side, sides, 3);
            ImGui::SliderFloat(i18n::tr_lit("Separación##lamp"), &st.lamp_step, 10.f, 60.f, "%.0f m");
            ImGui::SliderFloat(i18n::tr_lit("Hacia adentro del borde"), &st.lamp_in, -2.f, 4.f, "%.1f m");
            ImGui::BeginDisabled(which.empty());
            if (wide(D::LampRow, i18n::tr_lit("Poner la fila"))) st_lamps();
            ImGui::EndDisabled();
        }
        ImGui::EndDisabled();
        if (st.go == 1) ImGui::SetNextItemOpen(true), ImGui::SetScrollHereY(0.f), st.go = 0;
        if (dm::header(D::Deck, i18n::tr_lit("Puentes, trincheras y túneles"))) {
            auto& r = st.rise;
            if (!r.on) {
                ImGui::BeginDisabled(which.empty());
                if (wide(D::Rise, i18n::tr_lit("Subir o bajar las calles elegidas"))) st_rise_begin();
                if (left(D::Deck, i18n::tr_lit("Tablero como está"), i18n::tr_lit("Un puente del estilo de abajo, sin mover la calle, con columnas donde el terreno queda lejos."))) st_deck(true);
                if (right(D::Rise, i18n::tr_lit("Sacar tablero"))) st_deck(false);
                ImGui::EndDisabled();
            }
            const char* styles[] = {i18n::tr_lit("Viga de hormigón"), i18n::tr_lit("Losa con baranda"), i18n::tr_lit("Reticulado de acero"), i18n::tr_lit("Ladrillo")};
            bool ch = ImGui::Combo(i18n::tr_lit("Estilo"), &r.style, styles, 4);
            ImGui::SliderFloat(i18n::tr_lit("Altura"), &r.high, -10.f, 12.f, "%+.1f m");
            ch |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SliderFloat(i18n::tr_lit("Largo de cada rampa"), &r.ramp, 10.f, 300.f, "%.0f m");
            ch |= ImGui::IsItemDeactivatedAfterEdit();
            ch |= dm::check(D::Rise, i18n::tr_lit("Rampa al principio"), &r.at_start);
            ch |= dm::check(D::Rise, i18n::tr_lit("al final"), &r.at_end);
            ch |= dm::check(D::Pillars, i18n::tr_lit("Columnas"), &r.pillars);
            if (r.on) {
                if (ch) st_rise_apply(r.high);
                ImGui::TextWrapped("%s", i18n::tr_lit("RePág / AvPág: medio metro (con Mayús, 10 cm)."));
                if (!r.said.empty()) ImGui::TextWrapped("%s", r.said.c_str());
                if (r.undo == 0 && ImGui::Button(i18n::tr_lit("Aplicar"), ImVec2(half, 0.f))) st_rise_apply(r.high);
                if (r.undo == 0) ImGui::SameLine();
                if (ImGui::Button(i18n::tr_lit("Listo"), ImVec2(-FLT_MIN, 0.f))) r.on = false;
            }
            bool un = st.under;
            if (dm::check(D::Under, i18n::tr_lit("Ver bajo tierra (Mayús+U)"), &un)) {
                st.under = un;
                for (const auto& c : terrain_chunks)
                    if (c.alive) renderer.set_chunk_wireframe(c.chunk, un);
            }
        }
        ImGui::BeginDisabled(st.rise.on);
        if (dm::header(D::DrawCurve, i18n::tr_lit("Dibujar calles"))) {
            ImGui::SeparatorText(i18n::tr_lit("Una calle, punto por punto"));
            const char* kinds[] = {i18n::tr_lit("Seguir una calle, con curva"), i18n::tr_lit("Recta"), i18n::tr_lit("Con una esquina redondeada"), i18n::tr_lit("Con dos esquinas redondeadas")};
            static constexpr D draw_ids[4] = {D::DrawCurve, D::DrawStraight, D::DrawCorner, D::DrawTwoCorners};
            if (dm::combo(D::DrawCurve, i18n::tr_lit("Forma"), &st.draw_kind, kinds, draw_ids, 4)) st.pts.clear();
            if (st.draw_kind >= 2) ImGui::SliderFloat(i18n::tr_lit("Radio máximo"), &st.draw_r, 8.f, 400.f, "%.0f m");
            pick(draw_ids[st.draw_kind], i18n::tr_lit("Dibujar con clics"), StreetTools::draw,
                 i18n::tr_lit("Del tipo del .sli del catálogo, o de la calle elegida. Cerca de la punta de otra calle se engancha a ella, con su altura. Donde cruza otras se hacen los cruces."));
            dm::check(D::Parallel, i18n::tr_lit("Con sus paralelas (medidas de abajo)"), &st.draw_par);
            ImGui::SeparatorText(i18n::tr_lit("Bifurcación"));
            const char* forks[] = {i18n::tr_lit("En Y"), i18n::tr_lit("Sigue derecho y sale una a la derecha"), i18n::tr_lit("Sigue derecho y sale una a la izquierda")};
            static constexpr D fork_ids[3] = {D::ForkY, D::ForkR, D::ForkL};
            dm::combo(D::ForkY, i18n::tr_lit("Forma##fork"), &st.fork_shape, forks, fork_ids, 3);
            ImGui::SliderFloat(i18n::tr_lit("Ángulo"), &st.fork_angle, 10.f, 70.f, "%.0f°");
            ImGui::SliderFloat(i18n::tr_lit("Largo de cada rama"), &st.fork_len, 10.f, 150.f, "%.0f m");
            if (st.fork_shape != 0) dm::check(D::CopyKind, i18n::tr_lit("La que sale, del tipo copiado o del catálogo"), &st.fork_slip);
            pick(fork_ids[st.fork_shape], i18n::tr_lit("Abrir en dos la punta de una calle"), StreetTools::fork);
            ImGui::SeparatorText(i18n::tr_lit("Paralelas a las elegidas"));
            ImGui::DragFloat(i18n::tr_lit("Distancia entre medios"), &st.par, 0.1f, 3.f, 300.f, "%.1f m");
            ImGui::SliderInt(i18n::tr_lit("Cuántas"), &st.par_n, 1, 8);
            dm::check(D::Parallel, i18n::tr_lit("A la derecha de la flecha"), &st.par_right);
            ImGui::BeginDisabled(which.empty());
            if (wide(D::Parallel, i18n::tr_lit("Hacer las paralelas"))) st_parallel();
            ImGui::EndDisabled();
            ImGui::SeparatorText(i18n::tr_lit("Manzanas"));
            ImGui::SliderInt(i18n::tr_lit("A lo ancho"), &st.bx, 1, 8);
            ImGui::SliderInt(i18n::tr_lit("A lo largo"), &st.by, 1, 8);
            ImGui::DragFloat(i18n::tr_lit("Ancho de la manzana"), &st.bw, 1.f, 50.f, 400.f, "%.0f m");
            ImGui::DragFloat(i18n::tr_lit("Largo de la manzana"), &st.bh, 1.f, 50.f, 400.f, "%.0f m");
            ImGui::SliderFloat(i18n::tr_lit("Giro"), &st.bturn, -90.f, 90.f, "%.0f°");
            pick(D::Blocks, i18n::tr_lit("Poner las manzanas, con sus cruces"), StreetTools::blocks);
            ImGui::SeparatorText(i18n::tr_lit("Rotonda ovalada"));
            ImGui::SliderFloat(i18n::tr_lit("Medio largo"), &st.oa, 15.f, 80.f, "%.0f m");
            st.ob = (std::clamp)(st.ob, st.oa * 0.5f, st.oa);
            ImGui::SliderFloat(i18n::tr_lit("Medio ancho"), &st.ob, st.oa * 0.5f, st.oa, "%.0f m");
            ImGui::SliderFloat(i18n::tr_lit("Giro##oval"), &st.oturn, -90.f, 90.f, "%.0f°");
            pick(D::Oval, i18n::tr_lit("Poner la rotonda; las calles que la tocan entran"), StreetTools::oval);
            ImGui::TextDisabled("%s", i18n::tr_lit("Usan el .sli del catálogo, o el de la calle elegida."));
        }
        if (dm::header(D::Wave, i18n::tr_lit("Onda verde"))) {
            const char* ways[] = {i18n::tr_lit("En el sentido de la flecha"), i18n::tr_lit("Al revés"), i18n::tr_lit("Las dos manos")};
            ImGui::SliderFloat(i18n::tr_lit("Velocidad"), &st.speed, 20.f, 70.f, "%.0f km/h");
            ImGui::Combo(i18n::tr_lit("Mano"), &st.wave, ways, 3);
            ImGui::BeginDisabled(which.empty() || st.wave_job || st.waiting);
            if (wide(D::Wave, i18n::tr_lit("Coordinar los semáforos de estas calles"))) st_wave();
            ImGui::EndDisabled();
            if (!st.wave_said.empty()) ImGui::TextWrapped("%s", st.wave_said.c_str());
        }
        ImGui::EndDisabled();
        if (dm::header(D::Compare, i18n::tr_lit("Comparar con el recorrido de una línea"))) {
            ImGui::SetNextItemWidth(90.f);
            const bool enter = ImGui::InputText(i18n::tr_lit("Línea"), st.line, sizeof st.line, ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            ImGui::BeginDisabled(st.net_find || st.net_line);
            if (ImGui::Button(st.net_find || st.net_line ? i18n::tr_lit("Buscando...") : i18n::tr_lit("Buscar")) || (enter && !st.net_find && !st.net_line)) st_line_find();
            for (const auto& [id, name] : st.lines)
                if (ImGui::Selectable((name + "##" + std::to_string(id)).c_str())) st_line_load(id);
            ImGui::EndDisabled();
            if (!st.route.empty()) {
                ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.4f, 1.f), i18n::tr_lit("%.0f m sobre una calle"), st.route_ok);
                ImGui::TextColored(ImVec4(1.f, 0.67f, 0.2f, 1.f), i18n::tr_lit("%.0f m con la calle corrida"), st.route_near);
                ImGui::TextColored(ImVec4(1.f, 0.3f, 0.25f, 1.f), i18n::tr_lit("%.0f m sin calle"), st.route_off);
                if (st.route_out > 1.f) ImGui::TextDisabled(i18n::tr_lit("%.0f m fuera de lo que está cargado"), st.route_out);
                for (std::size_t i = 0; i < st.gaps.size() && i < 40; ++i) {
                    char b[96];
                    std::snprintf(b, sizeof b, i18n::tr_lit("Ir al hueco de %.0f m##gap%d"), st.gaps[i].len, static_cast<int>(i));
                    if (ImGui::SmallButton(b)) {
                        camera.target_x = st.gaps[i].x, camera.target_y = st.gaps[i].y;
                        camera.target_z = sample_terrain_editor_xy(st.gaps[i].x, st.gaps[i].y);
                    }
                }
                if (ImGui::Button(i18n::tr_lit("Borrar la comparación"))) st.route.clear(), st.gaps.clear();
            }
        }
        ImGui::PopItemWidth();
        ImGui::EndDisabled();
        ImGui::End();
    };
