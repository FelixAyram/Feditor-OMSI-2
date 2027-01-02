    // ---------------------------------------------------------------------------------------------------------------
    // Streets while they are laid, and the crossings that follow them:
    //  - Ctrl while placing (N) or following (RR): the lane under the mouse is the target (its end or anywhere along
    //    it); the street's own lane lines up with it, its direction, height and slope too;
    //  - the street being laid or changed is tinted, with its length and the angle to its neighbour;
    //  - a street brought up against another (its end on it or up to 12 m short, or laid across it) gets its crossing by
    //    itself when let go; where it would be shows as a ring meanwhile;
    //  - "Cruces de un clic": where streets end or meet, the crossing shows tinted under the mouse; a click makes it
    //    (streets cut back / split as needed). In the middle of a street, it opens side streets there: one on the side
    //    of the mouse, or both when it is on the centre line;
    //  - a crossing made this way, or saved from the creator in this session, is made again when its streets change.
    // ---------------------------------------------------------------------------------------------------------------
    struct LaneSnap {
        bool ok = false;
        std::int32_t owner = 0;
        int path = -1;
        float x = 0.f, y = 0.f, z = 0.f;
        float heading = 0.f; // the new street's there: leaving it (for its start) / arriving on it (for its end)
        float grad = 0.f;    // % along that heading
        float u = 0.f;       // the lane's lateral, right of that heading
        int flow = 0;        // its traffic: +1 along that heading, -1 against, 0 both ways
        float width = 3.f;
    };
    LaneSnap lane_mark;
    double lane_mark_t = -10.0;
    // where a point is along a spline's centre line (not clamped)
    auto street_along = [](const map::SplineInst& s, float x, float y) {
        const float h = s.heading_deg * 0.0174532925f, dx = std::sin(h), dy = std::cos(h);
        const float px = x - s.position.x, py = y - s.position.y;
        if (std::fabs(s.radius) < 1e-3f || std::fabs(s.radius) > 20000.f) return px * dx + py * dy;
        const float R = s.radius, aR = std::fabs(R), ux = -dy * R, uy = dx * R; // (from the centre to the start)
        const float cx = s.position.x - ux, cy = s.position.y - uy, vx = x - cx, vy = y - cy;
        float a = std::atan2(vx * dx + vy * dy, (vx * ux + vy * uy) / aR);
        if (a < 0.f && (a + 6.2831853f) * aR < s.length + 0.5f * (6.2831853f * aR - s.length)) a += 6.2831853f;
        return a * aR;
    };
    auto street_wrap = [](float d) {
        while (d > 180.f) d -= 360.f;
        while (d < -180.f) d += 360.f;
        return d;
    };
    // the cross-section's width right of the spline (as laid: a mirrored one turned over)
    auto street_span = [&](const map::SplineInst& s, float& lo, float& hi) {
        const auto def = spline::load_sli_shared(s.sli_path);
        lo = 1e9f, hi = -1e9f;
        if (!def) return false;
        for (const auto& pr : def->profiles)
            for (const auto& pp : pr) lo = (std::min)(lo, pp.x), hi = (std::max)(hi, pp.x);
        if (lo > hi)
            for (const auto& pa : def->paths) lo = (std::min)(lo, pa.lateral - 0.5f * pa.width), hi = (std::max)(hi, pa.lateral + 0.5f * pa.width);
        if (lo > hi) return false;
        if (s.mirror) {
            const float t = lo;
            lo = -hi, hi = -t;
        }
        return true;
    };
    auto lane_flow = [](const map::SplineInst& s, const spline::SliPath& p) {
        if (p.direction == 2) return 0;
        const int f = p.direction == 1 ? -1 : 1;
        return s.mirror ? -f : f;
    };
    auto lane_snap_find = [&](float mx, float my, float fw, float fh, const map::SplineInst& who, bool for_start) -> LaneSnap {
        LaneSnap out;
        const float keep = camera.ground_z;
        for (int pass = 0; pass < 2; ++pass) {
            const auto hit = camera.hit_ground_xy(mx, my, fw, fh);
            if (!hit) break;
            LaneSnap best;
            float bd = 1e9f;
            for (const auto& s : edit_splines) {
                if (s.id == who.id || s.length < 0.5f) continue;
                if (std::fabs(hit->x - s.position.x) > s.length + 30.f || std::fabs(hit->y - s.position.y) > s.length + 30.f) continue;
                if (panel.imgui_state().hidden_spline_ids.count(s.id)) continue;
                float a = (std::clamp)(street_along(s, hit->x, hit->y), 0.f, s.length);
                const auto c = spline::evaluate_spline(s, a);
                if (std::hypot(c.x - hit->x, c.y - hit->y) > 30.f) continue;
                const auto def = spline::load_sli_shared(s.sli_path);
                if (!def) continue;
                const float near_end = (std::min)(3.f, 0.3f * s.length);
                const bool e0 = a < near_end, e1 = a > s.length - near_end;
                if (e0) a = 0.f;
                if (e1) a = s.length;
                for (std::size_t k = 0; k < def->paths.size(); ++k) {
                    const auto& p = def->paths[k];
                    if (p.typ != 0) continue;
                    const auto e = spline::evaluate_spline(s, a, p.lateral, p.height);
                    const auto q = (e0 || e1) ? spline::evaluate_spline(s, (std::clamp)(street_along(s, hit->x, hit->y), 0.f, s.length), p.lateral, p.height) : e;
                    const float d = std::hypot(q.x - hit->x, q.y - hit->y);
                    if (d > 0.5f * (std::max)(p.width, 2.f) + 0.4f || d >= bd) continue;
                    bd = d;
                    best = {};
                    best.ok = true;
                    best.owner = s.id;
                    best.path = static_cast<int>(k);
                    best.x = e.x, best.y = e.y, best.z = e.z;
                    best.width = (std::max)(p.width, 2.f);
                    const int f = lane_flow(s, p);
                    const float hs = e.heading_rad * 57.2957795f;
                    bool back; // against the spline?
                    if (e0 || e1) back = for_start ? e0 : e1;
                    else if (f != 0) back = f < 0;
                    else back = std::fabs(street_wrap(hs - who.heading_deg)) > 90.f;
                    best.heading = street_wrap(hs + (back ? 180.f : 0.f));
                    best.flow = back ? -f : f;
                    best.u = p.lateral * (s.mirror ? -1.f : 1.f) * (back ? -1.f : 1.f);
                    const float g0 = (std::max)(0.f, a - 0.5f), g1 = (std::min)(s.length, a + 0.5f);
                    if (g1 - g0 > 0.1f) best.grad = (spline::evaluate_spline(s, g1).z - spline::evaluate_spline(s, g0).z) / (g1 - g0) * (back ? -100.f : 100.f);
                }
            }
            if (!best.ok) break;
            out = best;
            if (std::fabs(best.z - camera.ground_z) < 0.3f) break;
            camera.ground_z = best.z; // (a lane higher or lower than the plane the mouse was read on: read again there)
        }
        camera.ground_z = keep;
        if (out.ok) {
            lane_mark = out;
            lane_mark_t = glfwGetTime();
        }
        return out;
    };
    // the street's own lane for a target: the same way of traffic, then the nearest place across
    auto lane_snap_own = [&](const map::SplineInst& s, const LaneSnap& t) -> const spline::SliPath* {
        const auto def = spline::load_sli_shared(s.sli_path);
        if (!def) return nullptr;
        const spline::SliPath* best = nullptr;
        float bd = 1e9f;
        for (const auto& p : def->paths) {
            if (p.typ != 0) continue;
            const int f = lane_flow(s, p);
            const float d = std::fabs(p.lateral * (s.mirror ? -1.f : 1.f) - t.u) + (f != 0 && t.flow != 0 && f != t.flow ? 1000.f : 0.f);
            if (d < bd) bd = d, best = &p;
        }
        return best; // (in the definition the cache keeps)
    };
    auto lane_snap_start = [&](map::SplineInst& s, const LaneSnap& t) {
        const auto def = spline::load_sli_shared(s.sli_path);
        const auto* own = lane_snap_own(s, t);
        s.heading_deg = t.heading;
        const auto e = spline::evaluate_spline(s, 0.f, own ? own->lateral : 0.f, own ? own->height : 0.f);
        s.position.x += t.x - e.x;
        s.position.y += t.y - e.y;
        s.position.z += t.z - e.z;
        s.start_grad = t.grad;
    };
    snap_stand = [&](map::MapObjectInst& o, float x, float y) { apply_sco_follow_xy(o, x, y); };
    // the way round it lies stays as it is from one lane or joint to the next; Tab turns it
    auto snap_lane_hold = [&](LaneSnap& t) {
        const auto turn = [&]() {
            t.heading = street_wrap(t.heading + 180.f);
            t.grad = -t.grad, t.u = -t.u, t.flow = -t.flow;
        };
        if (snap_hold.at.valid && std::hypot(t.x - snap_hold.at.x, t.y - snap_hold.at.y) < 6.f && std::fabs(street_wrap(t.heading - snap_hold.d)) > 120.f) turn();
        if (snap_hold.tab) turn();
        snap_hold.at = {};
        snap_hold.at.valid = true;
        snap_hold.at.x = t.x, snap_hold.at.y = t.y, snap_hold.at.z = t.z;
        snap_hold.d = t.heading;
        snap_hold.turn = 0, snap_hold.ways = 2;
        snap_hold.shown_t = glfwGetTime();
        lane_mark = t;
    };
    auto lane_snap_end = [&](map::SplineInst& s, const LaneSnap& t) {
        const auto def = spline::load_sli_shared(s.sli_path);
        const auto* own = lane_snap_own(s, t);
        const float lat = own ? own->lateral : 0.f, hgt = own ? own->height : 0.f;
        float tx = t.x, ty = t.y;
        for (int it = 0; it < 6; ++it) { // (its lane there, not its middle: the middle's place depends on the curve)
            apply_spline_follow_to_point(s, tx, ty);
            const auto e = spline::evaluate_spline(s, s.length, lat, hgt);
            const float ex = t.x - e.x, ey = t.y - e.y;
            if (ex * ex + ey * ey < 1e-6f) break;
            tx += ex, ty += ey;
        }
        // the height: the end slope that gets there
        if (s.length > 1.f) {
            const float dz = t.z - hgt - s.position.z;
            if (s.use_delta_height || s.is_spline_h) s.delta_height = dz, s.end_grad = t.grad;
            else if (const float g = 200.f * dz / s.length - s.start_grad; std::fabs(g) < 15.f) s.end_grad = g;
        }
        const float off = street_wrap(spline::evaluate_spline(s, s.length).heading_rad * 57.2957795f - t.heading);
        if (std::fabs(off) > 2.f) {
            char b[160];
            std::snprintf(b, sizeof b, omsi::ui::i18n::tr_lit("Enganchada al carril; llega con %.0f° de diferencia (mové el inicio para que entre derecha)"), std::fabs(off));
            panel.set_status(b);
        }
    };

    // ---- crossings that follow their streets ----
    struct LiveCross {
        struct Entry {
            std::vector<std::int32_t> ids;
            editor::JunctionParams prm;
            std::vector<float> sig; // the streets as they were when it was made (from the first one)
            bool simple = false;    // a one-click one: a few options say it all (kept beside its .sco)
            float reach = 15.f;     // its farthest mouth from its middle
        };
        // a crossing to be made: the streets as it needs them
        struct Plan {
            bool ok = false, simple = true;
            float x = 0.f, y = 0.f, z = 0.f;
            std::vector<map::SplineInst> changed, added; // (added: with ids to be given)
            std::vector<std::pair<bool, std::size_t>> arms; // added? + index
            int sides = 0;                                  // side streets opened in the middle of one: 1 or 2
            std::int32_t replaces = 0;                      // an existing crossing's object that takes one more street
            editor::JunctionParams prm;
        };
        struct Job {
            std::atomic<bool> done{false};
            int kind = 0; // 0 shown under the mouse, 1 while a street moves, 2 for the map
            std::int32_t obj = 0;
            Entry e;
            editor::JunctionResult res;
            std::filesystem::path sco;
            std::string err;
        };
        bool adapt = false, click = false; // (adapt, join, guides: as kept in the settings, off to begin with)
        bool join = false; // a street brought up against another gets its crossing
        bool guides = false; // the street in hand tinted, with its measures
        std::vector<std::pair<float, float>> meets, todo; // where the street in hand would / those still to be made
        double meets_t = 0.0;
        bool todo_undo = true;
        bool pick = false; // (a street tool waits for a click on the map)
        std::unordered_map<std::string, Entry> by_path;
        std::unordered_set<std::string> none;
        std::vector<std::pair<std::int32_t, std::string>> objs, objs_next;
        std::size_t objs_at = 0;             // (the map's objects are gone through a few thousand a frame)
        std::vector<std::wstring> from_tool; // crossings saved from the creator
        double scan_t = 0.0, moved_t = -10.0, plan_t = 0.0;
        std::shared_ptr<Job> job;
        Plan plan;
        float plan_mx = 1e9f, plan_my = 1e9f, plan_cam = 0.f;
        bool plan_built = false;
        std::shared_ptr<Job> shown; // what is tinted
        double shown_t = 0.0;
        bool lmb_was = false;
        // the last shape of the street being worked on
        std::int32_t sel = 0;
        std::vector<float> sel_sig;
        double sel_t = -10.0;
        std::int32_t fresh = 0; // a street just laid: looked at when it is let go
        std::unordered_map<std::string, std::vector<float>> failed; // shapes that gave no crossing: not tried again
        std::string msg;
    } lc;
    lc.join = editor_ui_settings.street_auto_cross;
    lc.adapt = editor_ui_settings.street_cross_follow;
    lc.guides = editor_ui_settings.street_guides;
    auto lc_sig = [&](const std::vector<std::int32_t>& ids, std::vector<float>& out) {
        out.clear();
        const map::SplineInst* first = nullptr;
        for (const auto id : ids) {
            const map::SplineInst* s = nullptr;
            for (const auto& q : edit_splines)
                if (q.id == id) {
                    s = &q;
                    break;
                }
            if (!s) return false;
            if (!first) first = s;
            for (const float v : {s->position.x - first->position.x, s->position.y - first->position.y, s->position.z - first->position.z, s->heading_deg, s->length,
                                  std::fabs(s->radius) < 1e-3f ? 0.f : 1000.f / s->radius, s->start_grad, s->end_grad, s->delta_height, s->mirror ? 1.f : 0.f,
                                  static_cast<float>(std::hash<std::string>{}(omsi::path_utf8(s->sli_path)) % 100000)})
                out.push_back(v);
        }
        return true;
    };
    auto lc_same = [](const std::vector<float>& a, const std::vector<float>& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (std::fabs(a[i] - b[i]) > 0.03f) return false;
        return true;
    };
    auto lc_dir = [&]() {
        auto name = cfg.global.root.filename();
        if (name.empty()) name = cfg.global.root.parent_path().filename();
        return (cfg.omsi_root.empty() ? cfg.global.root.parent_path().parent_path() : cfg.omsi_root) / "Sceneryobjects" / "f4_cruces" / name;
    };
    // the few options a one-click crossing is made with, beside its .sco (so it follows its streets after a restart too)
    auto lc_write_note = [&](const std::filesystem::path& sco, const LiveCross::Entry& e) {
        std::ofstream f(std::filesystem::path(sco).replace_extension(".f4cruce"));
        f << "ids";
        for (const auto id : e.ids) f << " " << id;
        f << "\nkind " << e.prm.kind << "\nradius " << e.prm.corner_radius << "\ncrossings " << e.prm.crossings << "\nsignals " << e.prm.signals.enabled << "\nreach " << e.reach << "\n";
    };
    auto lc_read_note = [&](const std::filesystem::path& sco, LiveCross::Entry& e) {
        std::ifstream f(std::filesystem::path(sco).replace_extension(".f4cruce"));
        if (!f) return false;
        std::string line;
        while (std::getline(f, line)) {
            std::istringstream is(line);
            std::string k;
            is >> k;
            if (k == "ids")
                for (std::int32_t v; is >> v;) e.ids.push_back(v);
            else if (k == "kind") is >> e.prm.kind;
            else if (k == "radius") is >> e.prm.corner_radius;
            else if (k == "crossings") is >> e.prm.crossings;
            else if (k == "signals") is >> e.prm.signals.enabled;
            else if (k == "reach") is >> e.reach;
        }
        return e.ids.size() >= 2;
    };
    lc_old_note = [&](const std::filesystem::path& sco, editor::JunctionParams& prm, std::vector<std::int32_t>& ids) {
        LiveCross::Entry e;
        if (!lc_read_note(sco, e)) return false;
        prm = e.prm;
        ids = e.ids;
        return true;
    };
    auto lc_reach = [](const editor::JunctionResult& r) {
        float m = 5.f;
        for (const auto& a : r.arms) m = (std::max)(m, std::hypot(a.mouth_x - r.cx, a.mouth_y - r.cy));
        return m;
    };
    // the crossings on the map that follow their streets (looked for again when objects come or go)
    auto lc_objects = [&]() {
        for (int n = 0; n < 600 && lc.objs_at < edit_objects.size(); ++n, ++lc.objs_at) {
            const auto& o = edit_objects[lc.objs_at];
            if (o.id == junc.preview_obj || o.id == junc.edit_obj) continue; // (the creator has them)
            const auto& nat = o.sco_path.native();
            const bool ours = nat.find(L"f4_cruces") != std::wstring::npos;
            if (!ours && std::find(lc.from_tool.begin(), lc.from_tool.end(), nat) == lc.from_tool.end()) continue;
            const std::string key = omsi::path_utf8(o.sco_path);
            if (!lc.by_path.count(key)) {
                if (!ours || lc.none.count(key)) continue;
                LiveCross::Entry e;
                e.simple = lc_read_note(o.sco_path, e);
                if (!e.simple) {
                    // (saved from the creator there: its own note, with all its options)
                    static std::unordered_map<std::string, double> again; // (its streets not loaded yet: every few seconds)
                    if (const auto w = again.find(key); w != again.end() && glfwGetTime() < w->second) continue;
                    e = {};
                    int lost = 0;
                    if (!junc_note_of(o, e.prm, e.ids, lost)) {
                        lc.none.insert(key);
                        continue;
                    }
                    if (lost > 0 || e.ids.size() < 2) {
                        again[key] = glfwGetTime() + 5.0;
                        continue;
                    }
                    for (const auto& s : edit_splines)
                        if (std::find(e.ids.begin(), e.ids.end(), s.id) != e.ids.end()) {
                            const auto e0 = spline::evaluate_spline(s, 0.f), e1 = spline::evaluate_spline(s, s.length);
                            e.reach = (std::max)(e.reach, (std::min)(std::hypot(e0.x - o.position.x, e0.y - o.position.y), std::hypot(e1.x - o.position.x, e1.y - o.position.y)));
                        }
                }
                e.prm.quiet = true;
                if (!lc_sig(e.ids, e.sig)) continue; // (its streets are not all loaded yet)
                lc.by_path[key] = std::move(e);
            }
            lc.objs_next.push_back({o.id, key});
        }
        if (lc.objs_at < edit_objects.size()) return;
        lc.objs = std::move(lc.objs_next);
        lc.objs_next.clear();
        lc.objs_at = 0;
    };
    // a crossing saved from the creator: it follows its streets from now on (until the editor closes)
    lc_remember = [&](const std::filesystem::path& sco, const std::vector<std::int32_t>& ids, const editor::JunctionParams& prm, const editor::JunctionResult& r) {
        LiveCross::Entry e;
        e.ids = ids;
        e.prm = prm;
        e.reach = lc_reach(r);
        if (!lc_sig(e.ids, e.sig)) return;
        lc.by_path[omsi::path_utf8(sco)] = std::move(e);
        lc.from_tool.push_back(sco.native());
    };
    auto lc_start = [&](int kind, std::int32_t obj, LiveCross::Entry e, std::vector<map::SplineInst> pack) {
        if (lc.job) return false;
        auto j = std::make_shared<LiveCross::Job>();
        j->kind = kind;
        j->obj = obj;
        j->e = std::move(e);
        std::filesystem::path dir, stem;
        if (kind == 2) {
            // (a new file each time: an undone step finds the one it had)
            dir = lc_dir();
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            static int n = 0;
            do stem = "cruce_" + std::to_string(static_cast<long long>(std::time(nullptr))) + "_" + std::to_string(++n);
            while (std::filesystem::exists(dir / (omsi::path_utf8(stem) + ".sco"), ec));
        }
        lc.job = j;
        std::thread([j, pack = std::move(pack), root = cfg.omsi_root, dir, stem]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            try {
                j->res = editor::build_junction(pack, root, j->e.prm);
                if (j->kind == 2 && j->res.error.empty()) j->sco = editor::write_junction_sco(j->res, dir, omsi::path_utf8(stem), root, j->err);
            } catch (const std::exception& e) {
                j->res.error = e.what();
            } catch (...) {
                j->res.error = "junction worker failed";
            }
            j->done.store(true, std::memory_order_release);
        }).detach();
        return true;
    };
    auto lc_pack = [&](const std::vector<std::int32_t>& ids) {
        std::vector<map::SplineInst> pack;
        for (const auto id : ids)
            for (const auto& s : edit_splines)
                if (s.id == id) {
                    pack.push_back(s);
                    break;
                }
        return pack;
    };
    // the crossing on the map, in place of the one it was
    auto lc_put = [&](LiveCross::Job& j) {
        std::vector<float> now;
        if (!lc_sig(j.e.ids, now) || !lc_same(now, j.e.sig)) return; // (changed or undone meanwhile: looked at again)
        if (j.obj != 0) {
            if (std::none_of(edit_objects.begin(), edit_objects.end(), [&](const auto& o) { return o.id == j.obj; })) return;
            std::vector<std::int32_t> gone;
            for (const auto& o : edit_objects)
                if (o.varparent_id == j.obj) gone.push_back(o.id);
            for (const auto id : gone) junc_remove_obj(id);
            junc_remove_obj(j.obj);
        }
        // (the creator's helpers read its options: these for the moment)
        std::swap(junc.prm, j.e.prm);
        const auto id = junc_spawn(j.sco, j.res.cx, j.res.cy, j.res.cz, true, junc_rules(j.res));
        junc_spawn_poles(j.res, id, true);
        junc_spawn_props(j.res, id, true);
        std::swap(junc.prm, j.e.prm);
        scenery_scripts.sync(edit_objects, cfg.omsi_root);
        junc_ai_now(j.res.cx, j.res.cy);
        j.e.reach = lc_reach(j.res);
        if (j.e.simple) lc_write_note(j.sco, j.e);
        lc.by_path[omsi::path_utf8(j.sco)] = j.e;
        std::erase_if(lc.objs, [&](const auto& o) { return o.first == j.obj; });
        lc.objs.push_back({id, omsi::path_utf8(j.sco)});
        lc.objs_next.clear();
        lc.objs_at = 0;
        log::info("live crossing " + omsi::path_utf8(j.sco) + " roads " + std::to_string(j.e.ids.size()) + " links " + std::to_string(j.res.car_links) + " replaces " + std::to_string(j.obj));
        char b[160];
        std::snprintf(b, sizeof b, j.obj ? omsi::ui::i18n::tr_lit("Cruce adaptado a sus calles (%d)") : omsi::ui::i18n::tr_lit("Cruce creado: %d calles (Ctrl+Z lo deshace)"), static_cast<int>(j.res.arms.size()));
        panel.set_status(b);
    };
    auto lc_has_cars = [&](const map::SplineInst& s) {
        const auto def = spline::load_sli_shared(s.sli_path);
        return def && std::any_of(def->paths.begin(), def->paths.end(), [](const auto& p) { return p.typ == 0; });
    };
    // the piece of a spline from a to b, with the heights and slopes it has there
    auto lc_piece = [&](const map::SplineInst& s, float a, float b) {
        map::SplineInst o = s;
        const auto p = spline::evaluate_spline(s, a), q = spline::evaluate_spline(s, b);
        const auto slope = [&](float t) {
            const float t0 = (std::max)(0.f, t - 0.05f), t1 = (std::min)(s.length, t + 0.05f);
            return (spline::evaluate_spline(s, t1).z - spline::evaluate_spline(s, t0).z) / (std::max)(t1 - t0, 0.01f) * 100.f;
        };
        if (a > 0.f) o.start_grad = slope(a);
        if (b < s.length) o.end_grad = slope(b);
        o.position.x = p.x, o.position.y = p.y, o.position.z = p.z;
        o.heading_deg = p.heading_rad * 57.2957795f;
        o.length = b - a;
        o.delta_height = q.z - p.z;
        const float L = (std::max)(s.length, 0.01f);
        o.cant_start = s.cant_start + (s.cant_end - s.cant_start) * a / L;
        o.cant_end = s.cant_start + (s.cant_end - s.cant_start) * b / L;
        if (a > 0.f) o.skew_start = 0.f, o.prev_id = 0;
        if (b < s.length) o.skew_end = 0.f, o.next_id = 0;
        return o;
    };
    // what a crossing round (x, y) would take: the streets that end there cut back, the ones that run through split
    auto lc_plan = [&](float x, float y) -> LiveCross::Plan {
        LiveCross::Plan pl;
        struct Arm {
            std::size_t i;
            bool start = false, through = false;
            float along = 0.f, half = 4.f, dx = 0.f, dy = 0.f, dist = 0.f; // (dx, dy: out of the crossing; dist: its end's from the middle)
        };
        std::vector<Arm> ends, thru;
        const auto at = [&](std::size_t i, float a) { return spline::evaluate_spline(edit_splines[i], a); };
        for (std::size_t i = 0; i < edit_splines.size(); ++i) {
            const auto& s = edit_splines[i];
            if (s.length < 3.f || std::fabs(s.position.x - x) > s.length + 40.f || std::fabs(s.position.y - y) > s.length + 40.f) continue;
            if (panel.imgui_state().hidden_spline_ids.count(s.id) || !lc_has_cars(s)) continue;
            float lo = 0.f, hi = 0.f;
            if (!street_span(s, lo, hi)) continue;
            const float half = (std::max)(std::fabs(lo), std::fabs(hi));
            const float a = street_along(s, x, y), ca = (std::clamp)(a, 0.f, s.length);
            const auto c = at(i, ca);
            const float d = std::hypot(c.x - x, c.y - y);
            Arm r{i};
            r.half = half;
            if (a > 14.f && a < s.length - 14.f) {
                if (d < half + 4.f) r.through = true, r.along = a, thru.push_back(r);
                continue;
            }
            if (d > 28.f) continue;
            r.start = ca < 0.5f * s.length;
            const auto e = at(i, r.start ? 0.f : s.length);
            const float sg = r.start ? 1.f : -1.f;
            r.dx = std::sin(e.heading_rad) * sg, r.dy = std::cos(e.heading_rad) * sg;
            const float vx = x - e.x, vy = y - e.y, v = std::hypot(vx, vy);
            if (v > 9.f && -(vx * r.dx + vy * r.dy) < 0.6f * v) continue; // (it does not look this way)
            ends.push_back(r);
        }
        if (ends.size() + 2 * thru.size() < 2 || (ends.empty() && thru.size() < 2)) return pl;
        // the middle
        float cx = x, cy = y;
        if (thru.size() >= 2) {
            for (int it = 0; it < 12; ++it) {
                const auto p = at(thru[0].i, street_along(edit_splines[thru[0].i], cx, cy));
                const auto q = at(thru[1].i, street_along(edit_splines[thru[1].i], p.x, p.y));
                cx = q.x, cy = q.y;
            }
            const auto p = at(thru[0].i, street_along(edit_splines[thru[0].i], cx, cy)), q = at(thru[1].i, street_along(edit_splines[thru[1].i], cx, cy));
            if (std::hypot(p.x - q.x, p.y - q.y) > 1.f || std::fabs(p.z - q.z) > 1.2f) return pl; // (side by side, or a bridge)
        } else if (thru.size() == 1) {
            // where the street that ends here would run into it
            const auto& e = ends[0];
            const auto p = at(e.i, e.start ? 0.f : edit_splines[e.i].length);
            float t = 0.f;
            for (int it = 0; it < 12; ++it) {
                const float qx = p.x - e.dx * t, qy = p.y - e.dy * t;
                const auto q = at(thru[0].i, street_along(edit_splines[thru[0].i], qx, qy));
                t = (std::clamp)(-((q.x - p.x) * e.dx + (q.y - p.y) * e.dy), -20.f, 40.f);
                cx = q.x, cy = q.y;
            }
            if (std::fabs(at(thru[0].i, street_along(edit_splines[thru[0].i], cx, cy)).z - p.z) > 2.f) return pl;
        } else {
            // the point nearest to all their lines
            double a11 = 0, a12 = 0, a22 = 0, b1 = 0, b2 = 0, mx = 0, my = 0;
            for (const auto& e : ends) {
                const auto p = at(e.i, e.start ? 0.f : edit_splines[e.i].length);
                const double nx = -e.dy, ny = e.dx, c = nx * p.x + ny * p.y;
                a11 += nx * nx, a12 += nx * ny, a22 += ny * ny, b1 += nx * c, b2 += ny * c;
                mx += p.x, my += p.y;
            }
            const double det = a11 * a22 - a12 * a12;
            cx = static_cast<float>(mx / static_cast<double>(ends.size())), cy = static_cast<float>(my / static_cast<double>(ends.size()));
            if (det > 0.03 * static_cast<double>(ends.size() * ends.size())) {
                const float ix = static_cast<float>((b1 * a22 - b2 * a12) / det), iy = static_cast<float>((a11 * b2 - a12 * b1) / det);
                if (std::hypot(ix - cx, iy - cy) < 25.f) cx = ix, cy = iy;
            }
            if (ends.size() == 2 && ends[0].dx * ends[1].dx + ends[0].dy * ends[1].dy < -0.95f) return pl; // (one street going on)
        }
        if (std::hypot(cx - x, cy - y) > 25.f) return pl;
        // a crossing there already? One of ours takes the street that is not in it yet
        for (const auto& o : edit_objects) {
            const float d = std::hypot(o.position.x - cx, o.position.y - cy);
            if (d > 40.f || o.id == junc.preview_obj) continue;
            const auto it = lc.by_path.find(omsi::path_utf8(o.sco_path));
            if (it != lc.by_path.end()) {
                if (d > it->second.reach) continue;
                std::vector<float> sg;
                if (!lc_sig(it->second.ids, sg)) return pl;
                LiveCross::Plan q;
                std::vector<std::int32_t> ids = it->second.ids;
                for (const auto& e : ends) {
                    const auto id = edit_splines[e.i].id;
                    if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
                }
                if (ids.size() == it->second.ids.size()) return pl;
                for (const auto id : ids)
                    for (const auto& s : edit_splines)
                        if (s.id == id) q.arms.push_back({false, q.changed.size()}), q.changed.push_back(s);
                q.ok = true;
                q.replaces = o.id;
                q.x = o.position.x, q.y = o.position.y, q.z = o.position.z;
                q.prm = it->second.prm;
                q.simple = it->second.simple;
                return q;
            }
            if (d > 10.f) continue;
            if (const auto* sco = sco::load_sco(o.sco_path); sco && std::count_if(sco->paths.begin(), sco->paths.end(), [](const auto& p) { return p.type == 0; }) >= 2) return pl;
        }
        // which way each leaves, and how far back it has to end: clear of the others' width and a corner
        std::vector<Arm> all;
        for (auto e : ends) {
            const auto& s = edit_splines[e.i];
            const auto p = at(e.i, e.start ? 0.f : s.length);
            e.dist = -((cx - p.x) * e.dx + (cy - p.y) * e.dy); // (> 0: short of the middle; < 0: past it)
            all.push_back(e);
        }
        for (const auto& t : thru)
            for (const bool front : {true, false}) { // (what comes after the crossing, and what comes before)
                Arm e = t;
                e.start = front;
                e.along = street_along(edit_splines[t.i], cx, cy);
                const auto p = at(t.i, e.along);
                const float sg = front ? 1.f : -1.f;
                e.dx = std::sin(p.heading_rad) * sg, e.dy = std::cos(p.heading_rad) * sg;
                all.push_back(e);
            }
        if (all.size() < 2 || all.size() > 8) return pl;
        std::unordered_map<std::size_t, std::pair<float, float>> keep_thru;
        for (std::size_t k = 0; k < all.size(); ++k) {
            const auto& e = all[k];
            const auto& s = edit_splines[e.i];
            float need = 7.f;
            for (std::size_t j = 0; j < all.size(); ++j) {
                if (j == k) continue;
                const float sn = std::fabs(e.dx * all[j].dy - e.dy * all[j].dx), cs = e.dx * all[j].dx + e.dy * all[j].dy;
                if (sn < 0.35f) {
                    if (cs > 0.f) need = (std::max)(need, 22.f); // (nearly side by side)
                    continue;
                }
                need = (std::max)(need, (all[j].half + e.half * (std::max)(0.f, cs)) / sn + 5.f);
            }
            need = (std::min)(need, 32.f);
            if (e.through) {
                auto& kt = keep_thru.try_emplace(e.i, std::pair{0.f, s.length}).first->second;
                if (e.start) kt.second = e.along + need; // (the after part begins here)
                else kt.first = e.along - need;          // (the before part ends here)
                continue;
            }
            const float cut = need - e.dist;
            if (cut > 0.1f) {
                if (s.length - cut < 3.f) return pl;
                pl.changed.push_back(e.start ? lc_piece(s, cut, s.length) : lc_piece(s, 0.f, s.length - cut));
            } else {
                pl.changed.push_back(s);
            }
            pl.arms.push_back({false, pl.changed.size() - 1});
        }
        for (const auto& [i, kt] : keep_thru) {
            const auto& s = edit_splines[i];
            if (kt.first < 3.f || s.length - kt.second < 3.f) return pl;
            pl.arms.push_back({false, pl.changed.size()});
            pl.changed.push_back(lc_piece(s, 0.f, kt.first));
            pl.arms.push_back({true, pl.added.size()});
            pl.added.push_back(lc_piece(s, kt.second, s.length));
        }
        pl.x = cx, pl.y = cy, pl.z = at(all[0].i, all[0].through ? all[0].along : (all[0].start ? 0.f : edit_splines[all[0].i].length)).z;
        pl.prm = {};
        pl.prm.quiet = true;
        pl.prm.crossings = true;
        pl.prm.corner_radius = 6.f;
        // lights where two wide streets meet
        int wide = 0;
        for (const auto& e : all) {
            const auto def = spline::load_sli_shared(edit_splines[e.i].sli_path);
            wide += def && std::count_if(def->paths.begin(), def->paths.end(), [](const auto& p) { return p.typ == 0; }) >= 4 ? 1 : 0;
        }
        pl.prm.signals.enabled = wide >= 3;
        pl.ok = true;
        return pl;
    };
    // in the middle of one street: split there, with a side street of the same kind on the side of (x, y), or on both
    auto lc_plan_mid = [&](float x, float y) -> LiveCross::Plan {
        LiveCross::Plan pl;
        const map::SplineInst* s = nullptr;
        float along = 0.f, half = 4.f, bd = 1e9f;
        for (const auto& o : edit_splines) {
            if (o.length < 45.f || std::fabs(o.position.x - x) > o.length + 40.f || std::fabs(o.position.y - y) > o.length + 40.f) continue;
            if (panel.imgui_state().hidden_spline_ids.count(o.id)) continue;
            const float a = street_along(o, x, y);
            if (a < 1.f || a > o.length - 1.f) continue;
            const auto c = spline::evaluate_spline(o, a);
            const float d = std::hypot(c.x - x, c.y - y);
            float lo = 0.f, hi = 0.f;
            if (d >= bd || !lc_has_cars(o) || !street_span(o, lo, hi) || d > (std::max)(-lo, hi)) continue;
            s = &o, along = a, bd = d, half = (std::max)(std::fabs(lo), std::fabs(hi));
        }
        if (!s) return pl;
        const float need = (std::clamp)(half + 5.f, 7.f, 32.f);
        if (along - need < 5.f || s->length - along - need < 5.f) return pl;
        const auto c = spline::evaluate_spline(*s, along);
        for (const auto& o : edit_objects) { // (a crossing there already)
            const float d = std::hypot(o.position.x - c.x, o.position.y - c.y);
            if (d > 60.f || o.id == junc.preview_obj) continue;
            if (const auto it = lc.by_path.find(omsi::path_utf8(o.sco_path)); it != lc.by_path.end()) {
                if (d < it->second.reach + need) return pl;
                continue;
            }
            if (d > 25.f) continue;
            if (const auto* sco = sco::load_sco(o.sco_path); sco && std::count_if(sco->paths.begin(), sco->paths.end(), [](const auto& p) { return p.type == 0; }) >= 2) return pl;
        }
        const float rx = std::cos(c.heading_rad), ry = -std::sin(c.heading_rad); // (its right)
        const float u = (x - c.x) * rx + (y - c.y) * ry;
        pl.arms.push_back({false, 0});
        pl.changed.push_back(lc_piece(*s, 0.f, along - need));
        pl.arms.push_back({true, 0});
        pl.added.push_back(lc_piece(*s, along + need, s->length));
        for (const float sd : {1.f, -1.f}) {
            if (std::fabs(u) > 1.2f && u * sd < 0.f) continue;
            map::SplineInst o = *s;
            o.next_id = o.prev_id = 0;
            o.radius = 0.f, o.length = 40.f;
            o.cant_start = o.cant_end = o.skew_start = o.skew_end = 0.f;
            o.local_length = o.length_accum = 0.f;
            o.path_rules.clear();
            o.set_id = 0, o.set_index = o.set_count = 0, o.set_collapsed = false;
            o.position.x = c.x + rx * sd * need, o.position.y = c.y + ry * sd * need, o.position.z = c.z;
            o.heading_deg = street_wrap(c.heading_rad * 57.2957795f + 90.f * sd);
            // (as the ground goes on that side, as far as a street does)
            const float g = (std::clamp)((sample_terrain_editor_xy(o.position.x + rx * sd * o.length, o.position.y + ry * sd * o.length) -
                                          sample_terrain_editor_xy(o.position.x, o.position.y)) / o.length * 100.f, -8.f, 8.f);
            o.start_grad = o.end_grad = g;
            o.delta_height = g * o.length / 100.f;
            pl.arms.push_back({true, pl.added.size()});
            pl.added.push_back(std::move(o));
            ++pl.sides;
        }
        pl.x = c.x, pl.y = c.y, pl.z = c.z;
        pl.prm = {};
        pl.prm.quiet = true;
        pl.prm.crossings = true;
        pl.prm.corner_radius = 6.f;
        pl.ok = true;
        return pl;
    };
    // where a street meets others: an end on another one or up to 12 m short of it and looking at it, and where it is laid
    // across one
    auto lc_meets = [&](const map::SplineInst& s) {
        std::vector<std::pair<float, float>> out;
        if (s.length < 5.f || !lc_has_cars(s)) return out;
        const auto put = [&](float x, float y) {
            if (std::none_of(out.begin(), out.end(), [&](const auto& p) { return std::hypot(p.first - x, p.second - y) < 20.f; })) out.emplace_back(x, y);
        };
        std::vector<const map::SplineInst*> near_;
        const auto m = spline::evaluate_spline(s, 0.5f * s.length);
        for (const auto& o : edit_splines) {
            if (o.id == s.id || o.length < 3.f) continue;
            if (std::hypot(o.position.x - m.x, o.position.y - m.y) > 0.5f * s.length + o.length + 35.f) continue;
            if (!panel.imgui_state().hidden_spline_ids.count(o.id) && lc_has_cars(o)) near_.push_back(&o);
        }
        for (const bool at_end : {true, false}) {
            const auto p = spline::evaluate_spline(s, at_end ? s.length : 0.f);
            const float sg = at_end ? 1.f : -1.f, dx = std::sin(p.heading_rad) * sg, dy = std::cos(p.heading_rad) * sg;
            float best = 1e9f, bx = 0.f, by = 0.f;
            for (const auto* o : near_) {
                float lo = 0.f, hi = 0.f;
                if (!street_span(*o, lo, hi)) continue;
                const float half = (std::max)(-lo, hi);
                const auto q = spline::evaluate_spline(*o, (std::clamp)(street_along(*o, p.x, p.y), 0.f, o->length));
                if (std::fabs(q.z - p.z) < 2.f && std::hypot(q.x - p.x, q.y - p.y) < half + 1.f) {
                    if (const float d = std::hypot(q.x - p.x, q.y - p.y); d < best) best = d, bx = p.x, by = p.y;
                    continue;
                }
                float t = 0.f; // (along its line, to the other's middle)
                auto c = q;
                float a = 0.f;
                for (int it = 0; it < 12; ++it) {
                    a = street_along(*o, p.x + dx * t, p.y + dy * t);
                    c = spline::evaluate_spline(*o, (std::clamp)(a, 0.f, o->length));
                    t = (std::clamp)((c.x - p.x) * dx + (c.y - p.y) * dy, 0.f, half + 12.f);
                }
                if (a < 14.f || a > o->length - 14.f || std::hypot(p.x + dx * t - c.x, p.y + dy * t - c.y) > 0.7f || std::fabs(c.z - p.z) > 2.f) continue;
                if (std::fabs(dx * std::cos(c.heading_rad) - dy * std::sin(c.heading_rad)) < 0.35f || t >= best) continue; // (nearly alongside)
                best = t, bx = c.x, by = c.y;
            }
            if (best < 1e8f) put(bx, by);
        }
        for (const auto* o : near_) {
            float was = 0.f;
            bool have = false;
            const int n = (std::clamp)(static_cast<int>(s.length / 4.f), 2, 400);
            for (int k = 0; k <= n; ++k) {
                const float b = s.length * static_cast<float>(k) / static_cast<float>(n);
                const auto p = spline::evaluate_spline(s, b);
                const float a = street_along(*o, p.x, p.y);
                if (b < 14.f || b > s.length - 14.f || a < 14.f || a > o->length - 14.f) {
                    have = false;
                    continue;
                }
                const auto c = spline::evaluate_spline(*o, a);
                const float u = (p.x - c.x) * std::cos(c.heading_rad) - (p.y - c.y) * std::sin(c.heading_rad); // (the side of it)
                if (have && u * was <= 0.f && std::fabs(u) + std::fabs(was) < 8.f && std::fabs(c.z - p.z) < 1.2f) put(c.x, c.y);
                was = u, have = true;
            }
        }
        return out;
    };
    auto lc_plan_pack = [&](const LiveCross::Plan& p) {
        std::vector<map::SplineInst> v;
        std::int32_t tmp = 0x7ff00000;
        for (const auto& [add, k] : p.arms) {
            v.push_back(add ? p.added[k] : p.changed[k]);
            if (add) v.back().id = ++tmp;
        }
        return v;
    };
    // the plan done: the streets cut back or split now, its crossing when the worker has it (all one undo step)
    auto lc_do_plan = [&](LiveCross::Plan p, bool undo = true) {
        if (!p.ok || view_only) return false;
        if (lc.job && lc.job->kind != 2) lc.job.reset(); // (only something to look at: its thread ends on its own)
        if (lc.job) return false;
        if (undo) push_undo("one_click_crossing");
        std::vector<std::int32_t> nid;
        if (!p.added.empty()) alloc_spline_ids(p.added.size(), nid);
        for (std::size_t k = 0; k < p.added.size(); ++k) {
            auto& a = p.added[k];
            const auto old = a.id;
            a.id = nid[k];
            for (auto& s : edit_splines)
                if (s.id == a.next_id && s.prev_id == old) s.prev_id = a.id, upsert_transient_spline(s);
        }
        const auto redraw = [&](map::SplineInst& s) {
            set_spline_chunk_offset(s.id, 0.f, 0.f, 0.f);
            remesh_spline(s);
            upsert_transient_spline(s);
            persist_editor_xy(s.position.x, s.position.y);
            if (show_path_rails) ensure_path_rails_for_owner(s.id, false);
        };
        for (const auto& c : p.changed)
            for (auto& s : edit_splines)
                if (s.id == c.id) {
                    for (auto& o : edit_splines) { // (no longer end to end with the one it was cut from)
                        if (s.next_id != c.next_id && o.id == s.next_id && o.prev_id == s.id) o.prev_id = 0, upsert_transient_spline(o);
                        if (s.prev_id != c.prev_id && o.id == s.prev_id && o.next_id == s.id) o.next_id = 0, upsert_transient_spline(o);
                    }
                    const bool same = s.length == c.length && s.position.x == c.position.x && s.position.y == c.position.y;
                    s = c;
                    if (!same) redraw(s);
                    break;
                }
        for (const auto& a : p.added) {
            edit_splines.push_back(a);
            transient_splines.push_back(a);
            redraw(edit_splines.back());
        }
        sync_all_end_markers();
        refresh_editor_lists();
        LiveCross::Entry e;
        for (const auto& [add, k] : p.arms) e.ids.push_back(add ? p.added[k].id : p.changed[k].id);
        e.prm = p.prm;
        e.simple = p.simple;
        (void)lc_sig(e.ids, e.sig);
        auto pack = lc_pack(e.ids);
        lc.plan = {};
        lc.shown.reset();
        return lc_start(2, p.replaces, std::move(e), std::move(pack));
    };
    auto lc_owns_click = [&]() { return lc.pick || lc.click && lc.plan.ok && !junc.active && edit_mode == EditMode::None && !view_only; };
    // ---- drawing ----
    auto lc_tint_result = [&](const editor::JunctionResult& r, auto& proj, ImDrawList* dl) {
        static std::vector<ImVec2> v;
        static std::vector<char> ok;
        const auto n = r.mesh.vertices.size();
        v.resize(n);
        ok.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const auto& p = r.mesh.vertices[i].position;
            ok[i] = proj(r.cx + p[0], r.cy + p[1], r.cz + p[2] + 0.05f, v[i]);
        }
        const ImU32 col[4] = {IM_COL32(70, 140, 255, 110), IM_COL32(150, 195, 255, 120), IM_COL32(210, 230, 255, 170), IM_COL32(120, 200, 150, 130)};
        const auto keep = dl->Flags;
        dl->Flags &= ~ImDrawListFlags_AntiAliasedFill; // (thousands of small faces: no fringe between them)
        std::size_t drawn = 0;
        for (const auto& t : r.mesh.triangles) {
            if (t.material > 3 || !ok[t.i0] || !ok[t.i1] || !ok[t.i2]) continue;
            dl->AddTriangleFilled(v[t.i0], v[t.i1], v[t.i2], col[t.material]);
            if (++drawn > 14000) break;
        }
        dl->Flags = keep;
    };
    auto lc_label = [](ImDrawList* dl, ImVec2 p, const char* s) {
        const ImVec2 ts = ImGui::CalcTextSize(s);
        dl->AddRectFilled(ImVec2(p.x - ts.x * 0.5f - 6.f, p.y - ts.y * 0.5f - 3.f), ImVec2(p.x + ts.x * 0.5f + 6.f, p.y + ts.y * 0.5f + 3.f), IM_COL32(20, 17, 15, 215), 5.f);
        dl->AddText(ImVec2(p.x - ts.x * 0.5f, p.y - ts.y * 0.5f), IM_COL32(237, 228, 216, 255), s);
    };
    auto street_tint = [&](const map::SplineInst& s, auto& proj, ImDrawList* dl) {
        float lo = 0.f, hi = 0.f;
        if (!street_span(s, lo, hi)) return;
        const int n = (std::clamp)(static_cast<int>(s.length / 3.f), 1, 80);
        ImVec2 pl{}, pr{}, mid{};
        bool have = false, have_mid = false;
        for (int k = 0; k <= n; ++k) {
            const float a = s.length * static_cast<float>(k) / static_cast<float>(n);
            const auto l = spline::evaluate_spline(s, a, lo, 0.12f, std::nullopt, false), r = spline::evaluate_spline(s, a, hi, 0.12f, std::nullopt, false);
            ImVec2 ql{}, qr{};
            const bool ok = proj(l.x, l.y, l.z, ql) && proj(r.x, r.y, r.z, qr);
            if (ok && have) {
                dl->AddQuadFilled(pl, pr, qr, ql, IM_COL32(70, 140, 255, 70));
                dl->AddLine(pl, ql, IM_COL32(120, 180, 255, 230), 2.f);
                dl->AddLine(pr, qr, IM_COL32(120, 180, 255, 230), 2.f);
            }
            if (ok && k == n / 2) mid = ImVec2(0.5f * (ql.x + qr.x), 0.5f * (ql.y + qr.y)), have_mid = true;
            pl = ql, pr = qr, have = ok;
        }
        char b[96];
        if (have_mid) {
            if (std::fabs(s.radius) > 0.01f) std::snprintf(b, sizeof b, "%.1f m   R %.0f", s.length, std::fabs(s.radius));
            else std::snprintf(b, sizeof b, "%.1f m", s.length);
            lc_label(dl, mid, b);
        }
        // the angle with what each end touches (0: straight on)
        for (const bool at_end : {false, true}) {
            const auto p = spline::evaluate_spline(s, at_end ? s.length : 0.f);
            const float out_h = p.heading_rad * 57.2957795f + (at_end ? 0.f : 180.f);
            float best = 1e9f;
            for (const auto& o : edit_splines) {
                if (o.id == s.id || std::fabs(o.position.x - p.x) > o.length + 2.f || std::fabs(o.position.y - p.y) > o.length + 2.f) continue;
                const float a = street_along(o, p.x, p.y);
                if (a < -1.f || a > o.length + 1.f) continue;
                const auto q = spline::evaluate_spline(o, (std::clamp)(a, 0.f, o.length));
                if (std::hypot(q.x - p.x, q.y - p.y) > 1.2f || std::fabs(q.z - p.z) > 2.f) continue;
                const float h = q.heading_rad * 57.2957795f;
                float d = std::fabs(street_wrap(out_h - h - (a > o.length * 0.5f ? 180.f : 0.f)));
                if (a > 2.f && a < o.length - 2.f) d = (std::min)(d, 180.f - d); // (against its side)
                best = (std::min)(best, d);
            }
            ImVec2 q{};
            if (best < 1e8f && proj(p.x, p.y, p.z + 0.2f, q)) {
                std::snprintf(b, sizeof b, "%.0f°", best);
                lc_label(dl, ImVec2(q.x, q.y - 22.f), b);
            }
        }
    };
    auto street_live_tick = [&]() {
        namespace i18n = omsi::ui::i18n;
        const double now = glfwGetTime();
        if (auto& u = editor_ui_settings; lc.join != u.street_auto_cross || lc.adapt != u.street_cross_follow || lc.guides != u.street_guides) {
            u.street_auto_cross = lc.join, u.street_cross_follow = lc.adapt, u.street_guides = lc.guides;
            save_ui_settings_soon();
        }
        float fw = 1.f, fh = 1.f, sx = 1.f, sy = 1.f, wvp[16]{};
        junc_screen(fw, fh, wvp, sx, sy);
        auto proj = [&](float x, float y, float z, ImVec2& out) {
            float a = 0.f, b = 0.f;
            if (!world_to_screen(x, y, z, 0.f, 0.f, fw, fh, wvp, a, b)) return false;
            out = ImVec2(a * sx, b * sy);
            return true;
        };
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const bool lmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        const bool lmb_down = lmb && !lc.lmb_was;
        lc.lmb_was = lmb;
        // the street being laid or changed
        const map::SplineInst* cur = nullptr;
        if (edit_mode == EditMode::NewGrab || edit_mode == EditMode::NewFollow) cur = &new_spline_draft;
        else if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size()) {
            const auto& s = edit_splines[static_cast<std::size_t>(selected_spline)];
            std::vector<float> sg{s.position.x, s.position.y, s.position.z, s.heading_deg, s.length, s.radius};
            if (s.id != lc.sel) lc.sel = s.id, lc.sel_sig = sg;
            else if (!lc_same(sg, lc.sel_sig)) {
                // (a tile coming in moves the whole map's numbers at once: not an edit)
                if (std::fabs(sg[0] - lc.sel_sig[0]) + std::fabs(sg[1] - lc.sel_sig[1]) < 250.f) lc.sel_t = now;
                lc.sel_sig = sg;
            }
            if (now - lc.sel_t < 0.6 || edit_mode == EditMode::SplineFollow) cur = &s;
            if (edit_mode == EditMode::SplineFollow || edit_mode == EditMode::Grab || (lmb && now - lc.sel_t < 0.2)) lc.fresh = s.id;
        }
        if (lc.guides && cur && dl) street_tint(*cur, proj, dl);
        // where it would get a crossing
        if (lc.join && !view_only && cur && dl && !junc.active) {
            if (now - lc.meets_t > 0.12) lc.meets_t = now, lc.meets = lc_meets(*cur);
            for (const auto& [x, y] : lc.meets) {
                const auto z = spline::evaluate_spline(*cur, (std::clamp)(street_along(*cur, x, y), 0.f, cur->length)).z + 0.2f;
                ImVec2 last{}, c{};
                bool have = false;
                for (int k = 0; k <= 32; ++k) {
                    const float a = 6.2831853f * static_cast<float>(k) / 32.f;
                    ImVec2 q{};
                    const bool ok = proj(x + std::cos(a) * 7.f, y + std::sin(a) * 7.f, z, q);
                    if (ok && have) dl->AddLine(last, q, IM_COL32(110, 220, 130, 255), 3.f);
                    last = q, have = ok;
                }
                if (proj(x, y, z, c)) lc_label(dl, c, i18n::tr_lit("Acá se arma el cruce"));
            }
        }
        if (cur == &new_spline_draft) lc.fresh = new_spline_draft.id;
        // the lane it is hooked to: a dashed ring
        if (dl && now - lane_mark_t < 0.25) {
            ImVec2 last{};
            bool have = false;
            const float rad = 0.5f * lane_mark.width;
            for (int k = 0; k <= 48; ++k) {
                const float a = 6.2831853f * static_cast<float>(k) / 48.f;
                ImVec2 q{};
                const bool ok = proj(lane_mark.x + std::cos(a) * rad, lane_mark.y + std::sin(a) * rad, lane_mark.z + 0.15f, q);
                if (ok && have && (k / 2) % 2 == 0) dl->AddLine(last, q, IM_COL32(255, 205, 90, 255), 3.f);
                last = q, have = ok;
            }
            ImVec2 a{}, b{};
            const float h = lane_mark.heading * 0.0174532925f;
            if (proj(lane_mark.x, lane_mark.y, lane_mark.z + 0.15f, a) && proj(lane_mark.x + std::sin(h) * 3.f, lane_mark.y + std::cos(h) * 3.f, lane_mark.z + 0.15f, b))
                junc_arrow_head(dl, a, b, IM_COL32(255, 205, 90, 255));
        }
        // joined with Ctrl: what Tab does, beside the mouse
        if (dl && now - snap_hold.shown_t < 0.15) {
            char b[96];
            if (snap_hold.ways > 2) std::snprintf(b, sizeof b, i18n::tr_lit("Tab: otra posición (%d de %d)"), snap_hold.turn % snap_hold.ways + 1, snap_hold.ways);
            else std::snprintf(b, sizeof b, "%s", i18n::tr_lit("Tab: darla vuelta"));
            const ImVec2 m = ImGui::GetMousePos(), z = ImGui::CalcTextSize(b), p(m.x + 22.f, m.y + 18.f);
            dl->AddRectFilled(ImVec2(p.x - 7.f, p.y - 4.f), ImVec2(p.x + z.x + 7.f, p.y + z.y + 4.f), IM_COL32(18, 20, 24, 225), 5.f);
            dl->AddText(p, IM_COL32(255, 205, 90, 255), b);
        }
        // a worker that is done
        if (lc.job && lc.job->done.load(std::memory_order_acquire)) {
            auto j = std::move(lc.job);
            lc.job.reset();
            const bool bad = !j->res.error.empty() || (j->kind == 2 && j->sco.empty());
            if (j->kind == 2) {
                lc.shown.reset();
                if (!bad) lc_put(*j);
                else {
                    const std::string why = j->res.error.empty() ? j->err : j->res.error;
                    panel.set_status(i18n::tr_lit("El cruce no se pudo hacer: ") + why);
                    log::warn("live crossing failed: " + why);
                    for (const auto& [id, key] : lc.objs)
                        if (id == j->obj) lc.failed[key] = j->e.sig;
                }
            } else {
                lc.shown = bad ? nullptr : j;
                lc.shown_t = now;
                if (bad && j->kind == 0) lc.plan.ok = false;
            }
        }
        if (view_only) return;
        const bool busy = lmb || edit_mode != EditMode::None;
        // the creator's own preview follows its streets too
        if (junc.active && junc.have && now - lc.scan_t > (busy ? 0.4 : 0.15)) {
            lc.scan_t = now;
            static std::vector<float> was;
            static std::vector<std::int32_t> was_ids;
            std::vector<float> sg;
            if (lc_sig(junc.spline_ids, sg)) {
                if (was_ids == junc.spline_ids && !lc_same(was, sg)) junc_generate(false, true);
                was = sg;
                was_ids = junc.spline_ids;
            }
        }
        if (junc.active) {
            lc.plan = {};
            lc.shown.reset();
            return;
        }
        // crossings whose streets changed: shown tinted while they move (a few times a second), made again when let go
        if (lc.adapt) {
            lc_objects();
            if (!lc.job && !lc.objs.empty() && now - lc.scan_t > (busy ? 0.25 : 0.1)) {
                lc.scan_t = now;
                std::vector<float> sg;
                bool any = false;
                for (const auto& [id, key] : lc.objs) {
                    const auto& e = lc.by_path[key];
                    if (!lc_sig(e.ids, sg) || lc_same(sg, e.sig)) continue;
                    if (const auto f = lc.failed.find(key); f != lc.failed.end() && lc_same(f->second, sg)) continue;
                    any = true;
                    if (!busy && lc.moved_t < 0.0) lc.moved_t = now; // (a moment after the last change)
                    if (!busy && now - lc.moved_t < 0.2) break;
                    LiveCross::Entry n = e;
                    n.sig = sg;
                    n.prm.quiet = true;
                    n.prm.pole_opts.clear(); // (poles moved by hand stood by the old kerbs)
                    lc_start(busy ? 1 : 2, id, std::move(n), lc_pack(e.ids));
                    break;
                }
                if (!any || busy) lc.moved_t = -10.0;
            }
        }
        if (lc.shown && lc.shown->kind == 1 && (now - lc.shown_t > 1.5 || (!busy && !lc.job))) lc.shown.reset();
        // a street just laid or moved that meets others: its crossings by themselves, one after another
        if (!busy && lc.fresh != 0) {
            if (lc.join)
                for (const auto& s : edit_splines)
                    if (s.id == lc.fresh) {
                        lc.todo = lc_meets(s);
                        lc.todo_undo = true;
                        break;
                    }
            lc.fresh = 0;
        }
        if (!busy && !lc.todo.empty() && (!lc.job || lc.job->kind != 2)) {
            const auto [x, y] = lc.todo.front();
            lc.todo.erase(lc.todo.begin());
            if (auto pl = lc_plan(x, y); pl.ok && lc_do_plan(std::move(pl), lc.todo_undo)) lc.todo_undo = false; // (one undo step for them all)
        }
        // under the mouse: what a click would make
        if (!lc.click || lc.pick || edit_mode != EditMode::None || panel.imgui_state().spray_enabled) {
            if (lc.plan.ok || (lc.shown && lc.shown->kind == 0)) lc.plan = {}, lc.shown.reset();
        } else {
            float mx = 0.f, my = 0.f;
            input::cursor_to_framebuffer(window, mx, my, fw, fh);
            const bool ui = imgui_overlay.wants_capture_mouse() || panel.pointer_over_panel();
            const float cam = camera.target_x + camera.target_y * 0.7f + camera.radius + camera.theta * 13.f + camera.phi * 7.f;
            const bool moved = std::fabs(mx - lc.plan_mx) + std::fabs(my - lc.plan_my) > 2.f || cam != lc.plan_cam;
            if (ui) {
                lc.plan = {};
                if (lc.shown && lc.shown->kind == 0) lc.shown.reset();
            } else if (moved && !lmb && now - lc.plan_t > 0.1) {
                lc.plan_t = now;
                lc.plan_mx = mx, lc.plan_my = my, lc.plan_cam = cam;
                const float keep = camera.ground_z;
                camera.ground_z = camera.target_z;
                const auto hit = camera.hit_ground_xy(mx, my, fw, fh);
                camera.ground_z = keep;
                auto pl = hit ? lc_plan(hit->x, hit->y) : LiveCross::Plan{};
                if (hit && !pl.ok) pl = lc_plan_mid(hit->x, hit->y);
                const bool same = pl.ok && lc.plan.ok && std::hypot(pl.x - lc.plan.x, pl.y - lc.plan.y) < 0.3f && pl.arms.size() == lc.plan.arms.size();
                if (!same) {
                    lc.plan = std::move(pl);
                    lc.plan_built = false;
                    if (lc.shown && lc.shown->kind == 0) lc.shown.reset();
                }
            }
            if (lc.plan.ok && !lc.plan_built && !lc.job && !lmb) {
                LiveCross::Entry e;
                e.prm = lc.plan.prm;
                lc.plan_built = lc_start(0, 0, std::move(e), lc_plan_pack(lc.plan));
            }
            if (lc.plan.ok && lmb_down && !ui) {
                lc_do_plan(lc.plan);
            } else if (lc.plan.ok && dl && !lc.shown) {
                // (on its way: thin lines from the streets' ends to its middle)
                ImVec2 c{};
                if (proj(lc.plan.x, lc.plan.y, lc.plan.z + 0.2f, c)) {
                    dl->AddCircle(c, 7.f, IM_COL32(120, 180, 255, 255), 0, 2.f);
                    for (const auto& s : lc_plan_pack(lc.plan)) {
                        const auto a = spline::evaluate_spline(s, 0.f), b = spline::evaluate_spline(s, s.length);
                        const auto& e = std::hypot(a.x - lc.plan.x, a.y - lc.plan.y) < std::hypot(b.x - lc.plan.x, b.y - lc.plan.y) ? a : b;
                        ImVec2 q{};
                        if (proj(e.x, e.y, e.z + 0.2f, q)) dl->AddLine(c, q, IM_COL32(120, 180, 255, 220), 1.5f);
                    }
                }
            }
        }
        if (lc.shown && dl) {
            lc_tint_result(lc.shown->res, proj, dl);
            ImVec2 c{};
            if (lc.shown->kind == 0 && lc.plan.ok && proj(lc.plan.x, lc.plan.y, lc.plan.z + 0.5f, c)) {
                char b[128];
                std::snprintf(b, sizeof b, lc.plan.replaces ? i18n::tr_lit("Clic: sumar la calle al cruce (%d)")
                                         : lc.plan.sides == 1 ? i18n::tr_lit("Clic: abrir una calle de este lado (%d)")
                                         : lc.plan.sides == 2 ? i18n::tr_lit("Clic: abrir calles a los dos lados (%d)") : i18n::tr_lit("Clic: crear el cruce (%d calles)"), static_cast<int>(lc.plan.arms.size()));
                lc_label(dl, c, b);
            }
        }
    };
#include "mod_street_tools.inc.cpp"
    // Herramientas: these tools' entries
    ui::set_extra_tools_menu([&]() {
        namespace i18n = omsi::ui::i18n;
        ImGui::MenuItem(i18n::tr_lit("Asistente: pedir cambios con palabras"), nullptr, &panel.imgui_state().assistant_open);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Escribís «poné árboles a los dos lados de esta calle» y te muestra qué cambiaría antes de hacerlo. Funciona sin internet."));
        if (ImGui::MenuItem(i18n::tr_lit("Cruces de un clic"), nullptr, lc.click)) {
            lc.click = !lc.click;
            panel.set_status(lc.click ? i18n::tr_lit("Cruces de un clic: pasá el mouse donde se juntan calles y hacé clic. En medio de una calle, el clic abre una calle al costado.")
                                      : i18n::tr_lit("Cruces de un clic: apagado"));
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Donde terminan o se cortan calles se ve el cruce en azul: un clic lo crea con opciones comunes, "
                                                 "recortando las calles lo necesario. En medio de una calle abre una nueva del lado del mouse, "
                                                 "o a los dos lados si estás sobre el centro. Se deshace con Ctrl+Z."));
        ImGui::MenuItem(i18n::tr_lit("Cruce al arrimar una calle a otra"), nullptr, &lc.join);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Al soltar una calle con la punta sobre otra, hasta 12 m antes de llegar, o cruzándola, el cruce se arma solo. "
                                                 "Mientras la movés se ve dónde. Se deshace con Ctrl+Z."));
        ImGui::MenuItem(i18n::tr_lit("Los cruces siguen a sus calles"), nullptr, &lc.adapt);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Al mover o cambiar una calle, su cruce se vuelve a hacer solo (los de un clic, y los guardados desde "
                                                 "el creador mientras el editor siga abierto)."));
        if (ImGui::MenuItem(i18n::tr_lit("Objetos en fila al costado"), nullptr, row_obj.open)) row_obj.open = !row_obj.open;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Luces, árboles o conos cada tantos metros al costado de las calles elegidas, con azar y salteos."));
        ImGui::MenuItem(i18n::tr_lit("Herramientas de calle"), nullptr, &st.open);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Mano única, carriles, lomos, calles sin salida, pasos a nivel, Metrobús, puentes, farolas, paradas, manzanas, "
                                                 "rotondas ovaladas, onda verde y comparar con una línea."));
    });
#include "mod_street_live_test.inc.cpp"
    auto junx_draw_ui = [&]() {
        row_draw();
        st_draw();
        st_tick();
        street_live_tick();
        st_view();
        street_live_test();
    };
