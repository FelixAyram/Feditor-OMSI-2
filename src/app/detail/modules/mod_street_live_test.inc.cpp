    // Test hooks (with --map; results in the log as "junx_test", the editor stays open, nothing is saved):
    //  OMSI_TEST_JUNX=cross   two streets laid across each other next to the camera and one that ends on them: the
    //                         crossing made as a click does, then a street moved: it has to be made again by itself
    //  OMSI_TEST_JUNX=row     the row window over a new 120 m street, the first tree / lamp of the map, placed
    //  OMSI_TEST_JUNX=lane    a new street hooked to a lane of another (its start, then its end), left tinted
    //  OMSI_TEST_JUNX=snap    a street and a crossing moved with Ctrl to where two streets meet: neither turns over by
    //                         itself, Tab turns them, and they lie on the end each time
    //  OMSI_TEST_JUNX=lights  the creator with a crossing with traffic lights, its timeline held at second 12
    auto street_live_test = [&]() {
        static const std::string what = [] {
            const char* e = std::getenv("OMSI_TEST_JUNX");
            return std::string(e ? e : "");
        }();
        if (what.empty()) return;
        static int phase = 0, frame = 0;
        static std::vector<std::int32_t> ids;
        static double t0 = 0.0;
        static float x0 = 0.f, y0 = 0.f;
        if (phase >= 90 || ++frame < 400) return;
        const auto say = [&](bool ok, const std::string& s) {
            if (ok) log::info("junx_test " + what + ": " + s);
            else log::warn("junx_test FAIL " + what + ": " + s);
            if (!ok) phase = 99;
        };
        const auto by_id = [&](std::int32_t id) -> map::SplineInst* {
            for (auto& s : edit_splines)
                if (s.id == id) return &s;
            return nullptr;
        };
        if (phase == 0) lc.join = lc.adapt = lc.guides = true; // (off unless asked for)
        if (phase == 0) {
            auto sli = cfg.omsi_root / "Splines" / "Marcel" / "str_2spur_11m_SeeburgerStr1.sli";
            if (!std::filesystem::exists(sli)) sli = cfg.omsi_root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
            if (!std::filesystem::exists(sli)) return say(false, "no road sli");
            x0 = camera.target_x, y0 = camera.target_y;
            const float z = sample_terrain_editor_xy(x0, y0) + 0.3f;
            const auto lay = [&](float x, float y, float h, float len) {
                std::vector<std::int32_t> nid;
                alloc_spline_ids(1, nid);
                map::SplineInst s{};
                s.sli_path = sli;
                s.id = nid[0];
                s.length = len;
                s.heading_deg = h;
                s.position = {x, y, z, 0.f};
                edit_splines.push_back(s);
                upsert_transient_spline(s);
                remesh_spline(edit_splines.back());
                ids.push_back(s.id);
            };
            lay(x0 - 60.f, y0, 90.f, 120.f);
            if (what == "cross") {
                lay(x0, y0 - 60.f, 0.f, 58.f); // (from the south, ending on it)
                lc.click = true;
                auto pl = lc_plan(x0, y0 - 3.f);
                if (!pl.ok) return say(false, "no plan where a street ends on another");
                say(true, "plan arms " + std::to_string(pl.arms.size()) + " changed " + std::to_string(pl.changed.size()) + " added " + std::to_string(pl.added.size()));
                if (pl.arms.size() != 3 || !lc_do_plan(std::move(pl))) return say(false, "the plan was not three streets");
            } else if (what == "row") {
                selected_spline = static_cast<int>(edit_splines.size()) - 1;
                group_sel_spl = {selected_spline};
                group_sel_spl_ids = {ids[0]};
                row_obj.open = true;
                row_obj.side = 2;
                row_obj.spacing = 12.f;
                row_obj.jitter = 0.5f;
                row_obj.skip = 10;
                for (const auto& o : edit_objects) {
                    const auto n = omsi::path_utf8(o.sco_path.filename());
                    if (row_obj.sco.empty() || n.find("ree") != std::string::npos || n.find("aum") != std::string::npos || n.find("amp") != std::string::npos) row_obj.sco = o.sco_path;
                }
                if (row_obj.sco.empty()) return say(false, "no object on the map to use");
            } else if (what == "lane") {
                lay(x0 + 5.f, y0 + 30.f, 0.f, 25.f);
                auto* s = by_id(ids[1]);
                const auto* m = by_id(ids[0]);
                const auto def = spline::load_sli_shared(m->sli_path);
                for (std::size_t k = 0; k < def->paths.size(); ++k) {
                    const auto& p = def->paths[k];
                    if (p.typ != 0) continue;
                    const auto e = spline::evaluate_spline(*m, 40.f, p.lateral, p.height);
                    LaneSnap t;
                    t.ok = true, t.owner = m->id, t.path = static_cast<int>(k), t.x = e.x, t.y = e.y, t.z = e.z;
                    t.flow = lane_flow(*m, p) == 0 ? 0 : 1;
                    t.heading = 90.f + (lane_flow(*m, p) < 0 ? 180.f : 0.f);
                    t.u = p.lateral * (lane_flow(*m, p) < 0 ? -1.f : 1.f);
                    lane_snap_start(*s, t);
                    const auto* own = lane_snap_own(*s, t);
                    const auto q = spline::evaluate_spline(*s, 0.f, own->lateral, own->height);
                    const float d0 = std::hypot(q.x - t.x, q.y - t.y) + std::fabs(q.z - t.z);
                    s->position = {x0 - 60.f, y0 + 40.f, z, 0.f};
                    s->heading_deg = 120.f;
                    lane_snap_end(*s, t);
                    const auto r = spline::evaluate_spline(*s, s->length, own->lateral, own->height);
                    const float d1 = std::hypot(r.x - t.x, r.y - t.y), dz = std::fabs(r.z - t.z);
                    say(d0 < 0.02f && d1 < 0.05f && dz < 0.05f, "start off by " + std::to_string(d0) + " m, end by " + std::to_string(d1) + " m, height " + std::to_string(dz));
                    lane_mark = t;
                    break;
                }
                remesh_spline(*s);
                selected_spline = static_cast<int>(edit_splines.size()) - 1;
            } else if (what == "snap") {
                lay(x0 + 60.f, y0, 90.f, 60.f); // (goes on from the first one)
                lay(x0 + 5.f, y0 + 30.f, 0.f, 25.f);
                const auto def = spline::load_sli_shared(sli);
                int lane = 0;
                while (lane + 1 < static_cast<int>(def->paths.size()) && def->paths[static_cast<std::size_t>(lane)].typ != 0) ++lane;
                const auto end_of = [&](std::int32_t id, bool start) {
                    const auto* q = by_id(id);
                    const auto& l = def->paths[static_cast<std::size_t>(lane)];
                    const auto e = spline::evaluate_spline(*q, start ? 0.f : q->length, l.lateral, l.height);
                    PathEndpointPick p;
                    p.valid = true, p.owner_id = id, p.path_index = lane, p.is_start = start;
                    p.x = e.x, p.y = e.y, p.z = e.z, p.heading_deg = e.heading_rad * 57.2957795f;
                    return p;
                };
                const auto turned = [](float a, float b) { return std::fabs(std::remainder(a - b, 360.f)); };
                int bad = 0;
                for (const float h : {80.f, -100.f, 0.f}) {
                    for (const bool curved : {false, true}) {
                        auto* s = by_id(ids[2]);
                        s->heading_deg = h;
                        s->radius = curved ? 60.f : 0.f;
                        snap_reset();
                        snap_piece(s, nullptr, end_of(ids[0], false));
                        const float h0 = s->heading_deg;
                        const auto off = [&]() { // from the end it was joined to, of the lane it chose
                            float m = 1e9f;
                            for (const auto& l : def->paths)
                                for (int e = 0; e < 2; ++e) {
                                    const auto q = spline::evaluate_spline(*s, e ? s->length : 0.f, l.lateral, l.height);
                                    m = (std::min)(m, std::hypot(q.x - snap_hold.at.x, q.y - snap_hold.at.y) + std::fabs(q.z - snap_hold.at.z));
                                }
                            return m;
                        };
                        const float o0 = off();
                        for (int k = 0; k < 6; ++k) snap_piece(s, nullptr, end_of(ids[k & 1], (k & 1) != 0)); // (the mouse trembling at the joint)
                        const float h1 = s->heading_deg;
                        snap_hold.tab = true;
                        snap_piece(s, nullptr, end_of(ids[1], true));
                        snap_hold.tab = false;
                        const float h2 = s->heading_deg, o2 = off();
                        const bool ok = turned(h0, h1) < 0.1f && turned(h, h0) < (curved ? 120.f : 91.f) && std::fabs(turned(h1, h2) - 180.f) < (curved ? 30.f : 1.f) && o0 < 0.02f && o2 < 0.02f;
                        bad += ok ? 0 : 1;
                        log::info("snap street from " + std::to_string(h) + (curved ? " curved" : " straight") + ": " + std::to_string(h0) + ", trembling " + std::to_string(h1) +
                                  ", Tab " + std::to_string(h2) + ", off " + std::to_string(o0) + " / " + std::to_string(o2) + (ok ? "" : "  <-- WRONG"));
                        PathEndpointPick none;
                        snap_piece(s, nullptr, none);
                        if (turned(s->heading_deg, h) > 0.1f) ++bad, log::warn("snap: let go it did not get its heading back");
                    }
                }
                int objects = 0;
                for (auto& o : edit_objects) {
                    const auto* sco = sco::load_sco(o.sco_path);
                    if (!sco || sco->paths.empty() || objects >= 4) continue;
                    ++objects;
                    const auto was = o;
                    snap_reset();
                    snap_piece(nullptr, &o, end_of(ids[1], false));
                    const float y1 = o.rotation_deg.x;
                    for (int k = 0; k < 4; ++k) snap_piece(nullptr, &o, end_of(ids[1], false));
                    std::string s = "snap object " + omsi::path_utf8(o.sco_path.filename()) + " from " + std::to_string(was.rotation_deg.x) + ", " + std::to_string(snap_hold.ways) + " ways:";
                    const int ways = snap_hold.ways;
                    for (int k = 0; k < ways; ++k) {
                        float m = 1e9f, ang = 0.f;
                        for (int i = 0; i < static_cast<int>(sco->paths.size()); ++i)
                            for (int e = 0; e < 2; ++e) {
                                float ox = 0.f, oy = 0.f, oz = 0.f, oh = 0.f;
                                if (!object_path_endpoint_world(o, i, e == 0, ox, oy, oz, oh)) continue;
                                const float c = std::hypot(ox - snap_hold.at.x, oy - snap_hold.at.y) + std::fabs(oz - snap_hold.at.z);
                                const float a = turned(oh + o.rotation_deg.x, e == 0 ? 90.f : 270.f); // (straight on from the street)
                                if (c + a < m + ang) m = c, ang = a;
                            }
                        s += " " + std::to_string(o.rotation_deg.x) + " (off " + std::to_string(m) + ", " + std::to_string(ang) + " deg)";
                        if (m > 0.05f || ang > 1.f) ++bad, s += " <-- WRONG";
                        snap_hold.tab = true;
                        snap_piece(nullptr, &o, end_of(ids[1], false));
                        snap_hold.tab = false;
                    }
                    if (turned(o.rotation_deg.x, y1) > 0.1f) ++bad, s += " not back at the first";
                    log::info(s);
                    o = was;
                    sync_object_gpu(o);
                }
                snap_reset();
                say(bad == 0, std::to_string(bad) + " wrong, objects tried " + std::to_string(objects));
                phase = 99;
                return;
            } else if (what == "lights") {
                edit_splines.back().length = 44.f;
                remesh_spline(edit_splines.back());
                lay(x0 + 16.f, y0, 90.f, 44.f);
                lay(x0, y0 - 60.f, 0.f, 44.f);
                lay(x0, y0 + 16.f, 0.f, 44.f);
                junc_set_active(true);
                junc.added_ids = ids;
                junc.prm.crossings = true;
                junc.prm.signals.enabled = true;
                junc_generate(false);
                if (!junc.have) return say(false, junc.msg);
                junc.sig_head = 12.f;
                say(true, "lights " + std::to_string(junc.last.signals.lights.size()) + " cycle " + std::to_string(junc.last.signals.cycle));
                phase = 99;
                return;
            }
            t0 = glfwGetTime();
            phase = 1;
            return;
        }
        if (what == "lane") {
            lane_mark_t = lc.sel_t = glfwGetTime(); // (kept on show)
            return;
        }
        if (what == "row") {
            if (phase == 1 && glfwGetTime() - t0 > 4.0) { // (time for a picture of the places)
                say(!row_obj.at.empty(), "places " + std::to_string(row_obj.at.size()));
                if (phase == 99) return;
                row_place();
                phase = 2;
            } else if (phase == 2 && !row_obj.placing) {
                say(!row_obj.ids.empty(), "placed " + std::to_string(row_obj.ids.size()));
                phase = 99;
            }
            return;
        }
        if (what == "cross") {
            const auto live = [&]() {
                int n = 0;
                for (const auto& o : edit_objects) n += o.sco_path.native().find(L"f4_cruces") != std::wstring::npos ? 1 : 0;
                return n;
            };
            static std::filesystem::path first;
            if (glfwGetTime() - t0 > 20.0) return say(false, phase == 1 ? "no crossing after 20 s" : "not made again after its street moved");
            if (phase == 1 && live() == 1 && glfwGetTime() - t0 > 3.0) {
                for (const auto& o : edit_objects)
                    if (o.sco_path.native().find(L"f4_cruces") != std::wstring::npos) first = o.sco_path;
                auto* s = by_id(ids[1]);
                if (!s) return say(false, "its street is gone");
                s->position.x += 3.f;
                s->heading_deg += 8.f;
                remesh_spline(*s);
                upsert_transient_spline(*s);
                t0 = glfwGetTime();
                phase = 2;
            } else if (phase == 2 && live() == 1) {
                for (const auto& o : edit_objects)
                    if (o.sco_path.native().find(L"f4_cruces") != std::wstring::npos && o.sco_path != first) {
                        say(true, "PASS: made again in " + std::to_string(glfwGetTime() - t0) + " s");
                        phase = 99;
                        return;
                    }
            }
        }
    };
