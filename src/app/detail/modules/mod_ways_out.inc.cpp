    // ===== Which streets have a way out (omsi/ways_out.hpp): nobody is sent to a dead end to turn round there ======
    // The navigator's lanes end 450 m away and the jobs go up to 4 km: here all of the map that is loaded, only where each
    // lane begins and ends and a point every 12 m. Gathered a bit a frame, only while there are jobs; sorted out on a worker.
    struct WaysOut {
        omsi::ways::Table table;
        bool ready = false;
        std::vector<omsi::ways::Lane> lanes; // (being gathered)
        std::size_t spl = 0, obj = 0;        // so far
        std::size_t n_spl = 0, n_obj = 0;    // of the lists it is of
        double ox = 0, oy = 0;
        int at = 0; // 0 nothing to do, 1 gathering, 2 sorted out on the worker
        double t = -1e9, asked = -1e9, since = -1.0;
        std::int32_t path = 0;
        std::unordered_map<std::wstring, std::shared_ptr<std::vector<map::SplineInst>>> of_sco; // the drivable paths, null: none
        std::unordered_map<std::wstring, std::vector<int>> dir_of_sco;
        std::future<omsi::ways::Table> job;
    } ways;
    const auto ways_add = [&](const std::vector<XMFLOAT3>& q, int dir, float len) {
        const std::int32_t id = ways.path++;
        const auto way = [&](const XMFLOAT3& a, const XMFLOAT3& b, float& hx, float& hy) {
            const float dx = b.x - a.x, dy = b.y - a.y, n = (std::max)(std::hypot(dx, dy), 1e-4f);
            hx = dx / n, hy = dy / n;
        };
        const std::size_t n = q.size();
        for (const bool rev : {false, true}) {
            if ((dir == 0 && rev) || (dir == 1 && !rev)) continue;
            omsi::ways::Lane l;
            const auto& a = rev ? q[n - 1] : q[0];
            const auto& b = rev ? q[0] : q[n - 1];
            l.x0 = a.x, l.y0 = a.y, l.x1 = b.x, l.y1 = b.y, l.len = len, l.path = id;
            way(a, rev ? q[n - 2] : q[1], l.hx0, l.hy0);
            way(rev ? q[1] : q[n - 2], b, l.hx1, l.hy1);
            l.pts.reserve(n * 2);
            for (const auto& p : q) l.pts.push_back(p.x), l.pts.push_back(p.y);
            ways.lanes.push_back(std::move(l));
        }
    };
    // where along it: both ends, a metre in from either (which way it goes there), one every 12 m
    const auto ways_steps = [](float len, std::vector<float>& s) {
        s.clear();
        const float in = (std::min)(1.5f, len * 0.33f);
        s.push_back(0.f), s.push_back(in);
        for (float a = 12.f; a < len - 6.f; a += 12.f) s.push_back(a);
        s.push_back(len - in), s.push_back(len);
    };
    auto ways_tick = [&](double now) {
        auto& w = ways;
        if (w.at == 2) {
            if (w.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            auto t = w.job.get();
            w.at = 0;
            // (the lists are swapped while the map streams: one with much less on it is not the map)
            if (!w.ready || t.all > w.table.all * 0.5f || now - w.t > 60.0) {
                log::info("ways out: " + std::to_string(t.lanes) + " lanes, " + std::to_string(static_cast<int>(t.good)) + " of " + std::to_string(static_cast<int>(t.all)) + " m in a round");
                w.table = std::move(t), w.ready = true;
            }
            return;
        }
        if (now - w.asked > 90.0) { // (nobody asks: nothing is kept up to date)
            if (w.at == 1) w.at = 0, w.lanes.clear();
            return;
        }
        if (w.at == 0) {
            const bool same = w.n_spl == edit_splines.size() && w.n_obj == edit_objects.size() && w.ox == tile_ox && w.oy == tile_oy;
            if ((w.ready && same) || now - w.t < (w.ready ? 12.0 : 1.0) || edit_splines.empty()) return;
            w.lanes.clear(), w.spl = w.obj = 0, w.path = 0;
            w.n_spl = edit_splines.size(), w.n_obj = edit_objects.size(), w.ox = tile_ox, w.oy = tile_oy;
            w.at = 1, w.t = now;
        }
        // (moved to other coordinates, or fewer than there were: begun again)
        if (w.ox != tile_ox || w.oy != tile_oy || edit_splines.size() < w.n_spl || edit_objects.size() < w.n_obj) return void(w.at = 0);
        const auto t0 = std::chrono::steady_clock::now();
        const auto full = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > 0.35; };
        static std::vector<float> s_at;
        static std::vector<XMFLOAT3> s_q;
        for (; w.spl < w.n_spl; ++w.spl) {
            if ((w.spl & 7) == 7 && full()) return void(++w.spl);
            const auto& sp = edit_splines[w.spl];
            if (sp.length < 0.1f) continue;
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || def->only_editor) continue;
            ways_steps(sp.length, s_at);
            for (const auto& p : def->paths) {
                if (p.typ != 0) continue;
                s_q.clear();
                for (const float a : s_at) {
                    const auto q = spline::evaluate_spline(sp, a, p.lateral, p.height);
                    s_q.push_back({q.x, q.y, q.z});
                }
                ways_add(s_q, sp.mirror && p.direction != 2 ? (p.direction == 1 ? 0 : 1) : p.direction, sp.length);
            }
        }
        for (; w.obj < w.n_obj; ++w.obj) {
            if ((w.obj & 63) == 63 && full()) return void(++w.obj);
            const auto& ob = edit_objects[w.obj];
            const auto [it, fresh] = w.of_sco.try_emplace(ob.sco_path.native());
            if (fresh) {
                if (const auto sco = sco::load_sco(ob.sco_path))
                    for (const auto& path : sco->paths) {
                        if (path.type != 0) continue;
                        map::SplineInst mini = sco::sco_path_to_spline_inst(path);
                        float len = std::abs(path.length); // (as ai_build)
                        if (std::abs(path.radius) > 0.001f && len > 0.001f && len <= 360.f && len / std::abs(path.radius) > 3.2f) len = std::abs(path.radius) * len * (3.14159265f / 180.f);
                        mini.length = (std::max)(0.05f, len);
                        if (!it->second) it->second = std::make_shared<std::vector<map::SplineInst>>();
                        it->second->push_back(mini);
                        w.dir_of_sco[it->first].push_back(path.direction);
                    }
            }
            if (it->second) {
                const XMMATRIX m = sco_world_matrix(ob, nullptr, 0.f, 0.f, 0.f);
                const auto& dirs = w.dir_of_sco[it->first];
                for (std::size_t k = 0; k < it->second->size(); ++k) {
                    const auto& mini = (*it->second)[k];
                    ways_steps(mini.length, s_at);
                    s_q.clear();
                    for (const float a : s_at) {
                        const auto q = spline::evaluate_spline(mini, a);
                        XMFLOAT3 o{};
                        XMStoreFloat3(&o, xform_point(m, q.x, q.y, q.z));
                        s_q.push_back(o);
                    }
                    ways_add(s_q, dirs[k], mini.length);
                }
            }
            if (fresh && full()) return void(++w.obj); // (its file read)
        }
        w.at = 2;
        w.job = std::async(std::launch::async, [lanes = std::move(w.lanes), ox = w.ox, oy = w.oy] { return omsi::ways::table_of(lanes, ox, oy); });
        w.lanes = {};
    };
    // The round trip the street there (in the editor's own coordinates) is part of: -1 none, -2 no street known there;
    // -3: it is not known yet; -4: the map has no round trip at all (then any place will do)
    auto ways_at = [&](float x, float y) -> int {
        ways.asked = glfwGetTime();
        if (!ways.ready) return -3;
        if (ways.table.good < 1.f) return -4;
        return ways.table.part_at(x + tile_ox, y + tile_oy);
    };
