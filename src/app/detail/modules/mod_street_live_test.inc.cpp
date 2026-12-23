    // Test hooks (with --map; results in the log as "junx_test", the editor stays open, nothing is saved):
    //  OMSI_TEST_JUNX=cross   two streets laid across each other next to the camera and one that ends on them: the
    //                         crossing made as a click does, then a street moved: it has to be made again by itself
    //  OMSI_TEST_JUNX=row     the row window over a new 120 m street, the first tree / lamp of the map, placed
    //  OMSI_TEST_JUNX=lane    a new street hooked to a lane of another (its start, then its end), left tinted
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
                    const auto n = o.sco_path.filename().string();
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
