// ---- Playing together: the others' vehicles, the host's hour, weather and traffic ------------------------------------
// Included inside run_map_editor_app (setup_06), after mod_story and mod_play_mode. What is said, checked and smoothed is
// omsi::online (src/net/online, tried on Linux); here it is only taken from the editor and put on its screen.
//   One's own vehicle is never touched by what comes: only the others are drawn a little late. Who has the same file is
//   seen with it; else its shape in a few boxes (the model is never sent). Money and work are each one's own.
    struct NetPart { // the vehicle, and each one coupled behind it
        std::string file;                    // whole path, UTF-8
        omsi::online::Coupled link;          // (not of the first)
        omsi::online::Tail tail;
        double wheels = 6.0, base = 5.5;     // hitch to its rear axle; axle to axle
        int state = 0;                       // 0 its model is being read, 1 on the screen, -1 no model
        std::vector<std::pair<int, std::size_t>> ch; // mesh of its model, chunk
        std::shared_ptr<std::optional<omsi::model_cfg::ModelCfgDocument>> model;
        omsi::model_cfg::MeshAnimator anim;
    };
    struct NetLook { // what a worker finds out of a card: whether it is here, and the same
        std::atomic<bool> done{false};
        omsi::online::Match how = omsi::online::Match::missing;
        std::vector<NetPart> parts;
    };
    struct NetVeh {
        int card = -1;
        omsi::online::Card what;
        std::shared_ptr<NetLook> look;
        omsi::online::Match how = omsi::online::Match::missing;
        bool known = false, placed = false, seen = false;
        std::vector<NetPart> parts;
        std::size_t box = kNoChunk;
        omsi::online::Stand at;
        double speed = 0.0, turn = 0.0, roll_deg = 0.0, spin = 0.0; // m/s, degrees/s, of its body, of its wheels (rad)
        float color[3] = {0.35f, 0.62f, 0.95f};
        std::string who;
        std::array<double, 2> boxed{1e30, 1e30}; // where it stood when the bus last took note of it
    };
    struct NetPlay {
        std::map<int, NetVeh> vehs;              // by player
        std::map<std::uint16_t, NetVeh> cars;    // the host's traffic, by number
        // my own
        std::shared_ptr<std::pair<std::atomic<bool>, omsi::online::Card>> mine;
        std::string mine_for = "?";
        double x = 0, y = 0, z = 0, h = 0, t = -1, vx = 0, vy = 0, vz = 0, turn = 0;
        // the host's traffic
        double cars_t = 0, names_t = 0;
        std::unordered_map<std::string, std::uint16_t> names;
        std::vector<std::string> name_list;
        std::size_t names_told = 0;
        // how it was here before the host's hour came
        struct Before {
            bool on = false, run = false, traffic = false;
            float hour = 0.f, speed = 1.f;
            int day = 1, month = 1, year = 2000, weather = 0;
        } before;
        bool share = true, hit = true, tags = true; // the host: shares hour, weather, traffic; the others are solid; names
        double boxes_t = 0;
    } net_play;
    const auto net_upright = [](const std::string& s) { return std::filesystem::path(omsi::utf8_to_wide(s)); };

    // Metres of this editor for a place of the room's map
    struct NetPlaces {
        std::function<void(std::int32_t, std::int32_t, float, float, float&, float&)> to;
        omsi::coop::Session& room;
        ~NetPlaces() { room.play().places(nullptr, nullptr); } // (the room lives on when another map is opened)
    } net_places{[&](std::int32_t gx, std::int32_t gy, float x, float y, float& ex, float& ey) { coop_from_tile(gx, gy, x, y, ex, ey); }, coop};
    coop.play().places(
        [](void* with, std::int32_t gx, std::int32_t gy, float x, float y, double& mx, double& my) {
            float ex = 0.f, ey = 0.f;
            static_cast<NetPlaces*>(with)->to(gx, gy, x, y, ex, ey);
            mx = ex, my = ey;
        },
        &net_places);

    // The parts of a vehicle with what is needed to draw them (on a worker: it reads files)
    static const auto net_parts_of = [](const std::filesystem::path& bus) {
        std::vector<NetPart> out;
        const auto one = [&](const std::filesystem::path& f, double hitch) {
            NetPart p;
            p.file = omsi::wide_to_utf8(f.native());
            if (const auto doc = omsi::bus::load_bus(f); doc && !doc->axles.empty()) {
                double lo = 1e9, hi = -1e9;
                for (const auto& a : doc->axles) lo = (std::min)(lo, static_cast<double>(a.long_m)), hi = (std::max)(hi, static_cast<double>(a.long_m));
                p.base = (std::clamp)(hi - lo, 2.0, 12.0);
                p.wheels = (std::max)(std::fabs(hitch - lo), std::fabs(hitch - hi));
            }
            return p;
        };
        out.push_back(one(bus, 0.0));
        for (const auto& c : omsi::online::coupled_behind(bus)) out.push_back(one(c.file, c.own_y)), out.back().link = c;
        return out;
    };
    // Its shape out of the meshes seen from outside, each part in line behind the one before; else out of its box
    static const auto net_shape_of = [](const std::filesystem::path& bus, const omsi::online::Part& whole) {
        std::vector<omsi::online::Part> all;
        double oy = 0.0, oz = 0.0;
        bool turned = false;
        for (const auto& p : net_parts_of(bus)) {
            const auto doc = omsi::bus::load_bus(std::filesystem::path(omsi::utf8_to_wide(p.file)));
            if (!doc) break;
            if (!p.link.file.empty()) {
                oy += p.link.lead_y, oz += p.link.lead_z - p.link.own_z, turned = p.link.reversed;
                oy += turned ? p.link.own_y : -p.link.own_y;
            }
            const auto model = omsi::model_cfg::load_model_cfg(omsi::bus::resolve_model_cfg_path(*doc));
            const auto* lod = model ? omsi::model_cfg::primary_lod(*model) : nullptr;
            if (!lod) continue;
            for (const auto& m : lod->meshes) {
                if (m.mesh_file.empty() || m.is_shadow_mesh || (m.viewpoint != 0 && (m.viewpoint & 1) == 0) || (m.visible_var && m.visible_default != 0) || all.size() > 60000) continue;
                const auto s = omsi::vehicle::load_collision_shape(model->cfg_path.parent_path() / m.mesh_file);
                if (!s) continue;
                for (const auto& b : s->parts) {
                    // (what stands out of its own box is a bone, a lamp's cone, something put in its place by an animation)
                    if (std::fabs(b.center.x - doc->bbox_center_x) > doc->bbox_half_x + 0.4 || std::fabs(b.center.y - doc->bbox_offset_y) > doc->bbox_half_y + 0.4 || b.z1 > doc->bbox_center_z + doc->bbox_half_z + 0.8) continue;
                    const double k = turned ? -1.0 : 1.0;
                    all.push_back({static_cast<float>(b.center.x * k), static_cast<float>(b.center.y * k + oy), static_cast<float>((b.z0 + b.z1) * 0.5 + oz), static_cast<float>(b.half.x), static_cast<float>(b.half.y),
                                   static_cast<float>((b.z1 - b.z0) * 0.5), static_cast<float>(std::remainder(b.heading * 57.29577951308232, 360.0))});
                }
            }
        }
        auto s = omsi::online::shape_of(all);
        if (s.empty()) s.push_back(whole);
        return s;
    };
    const auto net_rel = [&](const std::filesystem::path& p) { return omsi::online::safe_rel(coop_rel(p), "Vehicles", {".bus", ".ovh"}); };

    // My vehicle's card: read once for each vehicle, on a worker
    auto net_my_card = [&] {
        auto& n = net_play;
        const std::string now = omsi_bus ? omsi_bus->bus_file : std::string();
        if (now != n.mine_for) {
            n.mine_for = now;
            auto job = std::make_shared<std::pair<std::atomic<bool>, omsi::online::Card>>();
            n.mine = job;
            if (now.empty()) job->first = true; // (none: a card with nothing on it)
            else {
                const auto& d = omsi_bus->doc;
                const omsi::online::Part whole{d.bbox_center_x, d.bbox_offset_y, d.bbox_center_z, d.bbox_half_x, d.bbox_half_y, d.bbox_half_z, 0.f};
                omsi::JobSystem::global().submit([job, whole, file = net_upright(now), rel = net_rel(net_upright(now))] {
                    try {
                        auto& c = job->second;
                        c.file = rel;
                        const auto lines = omsi::cfg::read_cfg_lines(file);
                        for (std::size_t i = 0; i + 2 < lines.size(); ++i)
                            if (lines[i].rfind("[friendlyname]", 0) == 0) {
                                c.name = omsi::online::clean_text(omsi::path_utf8(omsi::text_path(lines[i + 1])) + " " + omsi::path_utf8(omsi::text_path(lines[i + 2])), 80);
                                break;
                            }
                        if (c.name.empty()) c.name = omsi::online::clean_text(omsi::path_utf8(file.stem()), 80);
                        if (const auto doc = omsi::bus::load_bus(file)) c.print = omsi::online::print_of_vehicle(file, omsi::bus::resolve_model_cfg_path(*doc));
                        c.parts = net_shape_of(file, whole);
                    } catch (...) {
                        if (job->second.parts.empty()) job->second.parts.push_back(whole);
                    }
                    job->first.store(true, std::memory_order_release);
                });
            }
        }
        if (n.mine && n.mine->first.load(std::memory_order_acquire)) {
            coop.play().my_card(n.mine->second);
            n.mine.reset();
        }
    };

    auto net_drop = [&](NetVeh& v) {
        for (auto& p : v.parts)
            for (const auto& [m, c] : p.ch) renderer.release_chunk_gpu(c);
        v.parts.clear();
        if (v.box != kNoChunk) renderer.release_chunk_gpu(v.box);
        v.box = kNoChunk, v.known = false, v.look.reset();
    };
    auto net_card = [&](NetVeh& v, const omsi::online::Card& c, bool compare) {
        net_drop(v);
        v.card = c.number, v.what = c;
        if (c.file.empty()) {
            v.known = true;
            return;
        }
        v.look = std::make_shared<NetLook>();
        omsi::JobSystem::global().submit([look = v.look, c, compare, file = cfg.omsi_root / net_upright(c.file)] {
            try {
                std::error_code ec;
                const bool there = std::filesystem::is_regular_file(file, ec) && !ec;
                std::uint64_t print = 0;
                if (there && compare)
                    if (const auto doc = omsi::bus::load_bus(file)) print = omsi::online::print_of_vehicle(file, omsi::bus::resolve_model_cfg_path(*doc));
                look->how = compare ? omsi::online::match(c, there, print) : there ? omsi::online::Match::same : omsi::online::Match::missing;
                if (look->how == omsi::online::Match::same) look->parts = net_parts_of(file);
            } catch (...) {
                look->how = omsi::online::Match::missing;
            }
            look->done.store(true, std::memory_order_release);
        });
    };
    // The clones of a model that is up, each with the mesh it is (a file used twice: the second time the second of them)
    auto net_dress = [&](NetPart& p, AiTrafficProto& pr) {
        const auto* lod = pr.model->has_value() ? omsi::model_cfg::primary_lod(**pr.model) : nullptr;
        if (!lod) return p.state = -1, void();
        std::unordered_map<std::string, std::size_t> used;
        for (std::size_t i = 0; i < lod->meshes.size(); ++i) {
            const auto& m = lod->meshes[i];
            if (m.mesh_file.empty()) continue;
            std::string real;
            if (const auto as = pr.assets->meshes.find(m.mesh_file); as != pr.assets->meshes.end()) real = as->second.canon;
            if (real.empty()) {
                const auto lex = ((**pr.model).cfg_path.parent_path() / m.mesh_file).lexically_normal().u8string();
                real = ai_traffic_lower(std::string(lex.begin(), lex.end()));
            }
            const auto at = pr.by_file.find(real);
            if (at == pr.by_file.end()) continue;
            const std::size_t k = used[real]++;
            // (the cab and the saloon, the AI's own meshes, and what only shows when a switch says so stay out)
            if (k >= at->second.size() || m.is_shadow_mesh || (m.viewpoint != 0 && (m.viewpoint & 1) == 0) || (m.visible_var && m.visible_default != 0)) continue;
            if (const auto c = renderer.clone_chunk(at->second[k])) {
                renderer.set_chunk_visible(*c, false);
                renderer.set_chunk_size_cull_scale(*c, 5.f);
                p.ch.emplace_back(static_cast<int>(i), *c);
            }
        }
        p.model = pr.model;
        p.anim.init(**p.model);
        p.state = p.ch.empty() ? -1 : 1;
    };
    auto net_box = [&](NetVeh& v) {
        if (v.box != kNoChunk || v.what.parts.empty()) return;
        AvMesh m;
        for (const auto& b : v.what.parts) {
            const std::size_t from = m.v.size();
            av_box(m, 0.f, 0.f, 0.f, b.hx, b.hy, b.hz);
            const float a = b.turn * 0.0174532925f, c = std::cos(a), s = std::sin(a);
            for (std::size_t i = from; i < m.v.size(); ++i) {
                auto& q = m.v[i];
                const float x = q.position[0], y = q.position[1], nx = q.normal[0], ny = q.normal[1];
                q.position[0] = b.x + x * c + y * s, q.position[1] = b.y - x * s + y * c, q.position[2] = b.z + q.position[2];
                q.normal[0] = nx * c + ny * s, q.normal[1] = -nx * s + ny * c;
            }
        }
        v.box = av_upload(m);
        if (v.box != kNoChunk) renderer.set_chunk_visible(v.box, false);
    };
    // puts it where it is; true: a model of it is still on its way
    auto net_draw = [&](NetVeh& v, float dt) {
        bool waits = false;
        if (v.look && v.look->done.load(std::memory_order_acquire)) v.how = v.look->how, v.parts = std::move(v.look->parts), v.known = true, v.look.reset();
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        const double away = std::hypot(v.at.x - ex, v.at.y - ey);
        const bool show = v.placed && away < 1500.0;
        bool whole = !v.parts.empty();
        for (auto& p : v.parts) {
            if (p.state == 0 && show && ai_stopping) waits = true; // (the traffic is being taken away: its models with it)
            else if (p.state == 0 && show) {
                auto& pr = ai_traffic_proto(p.file);
                if (pr.state == 3 && pr.ok) net_dress(p, pr);
                else if (pr.state == 3 || pr.state == -1) p.state = -1;
                else waits = true;
            }
            whole = whole && p.state == 1;
        }
        v.spin = std::remainder(v.spin + v.speed * dt / 0.48, 6.283185307179586);
        omsi::online::Stand at = v.at;
        for (std::size_t i = 0; i < v.parts.size(); ++i) {
            auto& p = v.parts[i];
            if (i > 0 && v.placed) at = p.tail.follow(p.link, at, p.wheels);
            if (!show || !whole) {
                for (const auto& [m, c] : p.ch) renderer.set_chunk_visible(c, false);
                continue;
            }
            const XMMATRIX body = omsi_object_rotation_matrix(static_cast<float>(at.heading), static_cast<float>(at.pitch), i == 0 ? static_cast<float>(v.roll_deg) : 0.f) *
                                  XMMatrixTranslation(static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z));
            const bool moves = away < 200.0;
            if (moves) {
                const float steer = std::fabs(v.speed) > 0.5 ? static_cast<float>((std::clamp)(std::atan(-v.turn * 0.0174532925 * p.base / v.speed), -0.8, 0.8)) : 0.f;
                p.anim.update(**p.model, dt, [&](const std::string& name) {
                    if (name.rfind("Wheel_Rotation_", 0) == 0) return static_cast<float>(v.spin);
                    if (i == 0 && name.rfind("Axle_Steering_0", 0) == 0) return steer;
                    return 0.f;
                });
            }
            const auto& mats = p.anim.matrices_dx_transposed();
            for (const auto& [m, c] : p.ch) {
                XMMATRIX w = body;
                if (moves && static_cast<std::size_t>(m) < mats.size()) {
                    XMFLOAT4X4 s{};
                    std::memcpy(&s, mats[static_cast<std::size_t>(m)].data(), sizeof(s));
                    w = XMMatrixTranspose(XMLoadFloat4x4(&s)) * body;
                }
                renderer.set_chunk_world_matrix(c, store_world_transposed(w).data());
                renderer.set_chunk_visible(c, true);
            }
        }
        if (show && !whole) net_box(v);
        if (v.box != kNoChunk) {
            const bool boxed = show && !whole;
            if (boxed) {
                const XMMATRIX body = omsi_object_rotation_matrix(static_cast<float>(v.at.heading), static_cast<float>(v.at.pitch), static_cast<float>(v.roll_deg)) *
                                      XMMatrixTranslation(static_cast<float>(v.at.x), static_cast<float>(v.at.y), static_cast<float>(v.at.z));
                renderer.set_chunk_world_matrix(v.box, store_world_transposed(body).data());
                renderer.set_chunk_highlight(v.box, 1.f, v.color[0], v.color[1], v.color[2]);
            }
            renderer.set_chunk_visible(v.box, boxed);
        }
        return waits;
    };

    // --- what the others get of this one ---
    auto net_tell = [&](double now) {
        auto& n = net_play;
        const bool drives = bus_drive_active && omsi_bus, walks = coop_walk_active;
        net_my_card();
        omsi::online::State s;
        double x = 0, y = 0, z = 0, h = 0;
        if (drives) {
            const auto& b = *omsi_bus;
            x = b.x, y = b.y, z = b.z, h = b.heading_deg;
            s.pitch = b.pitch_deg, s.roll = b.roll_deg, s.flags = omsi::online::State::driving;
            OoStatus st{};
            if (b.oo && oo_status(b.oo, &st)) {
                s.steer = (std::clamp)(st.steering, -1.f, 1.f);
                if (st.brake > 0.05f) s.flags |= omsi::online::State::brake;
            }
        } else if (walks) {
            x = walk.x, y = walk.y, z = walk.z, h = walk.yaw * 57.2957795;
            s.pitch = (std::clamp)(walk.pitch * 57.2957795f, -89.f, 89.f), s.flags = omsi::online::State::walking;
            if (!walk.on_ground) s.flags |= omsi::online::State::airborne;
        } else {
            // (looking at the map: the avatar of always says where)
            if (omsi_bus) x = omsi_bus->x, y = omsi_bus->y, z = omsi_bus->z, h = omsi_bus->heading_deg;
            else x = camera.target_x, y = camera.target_y, z = camera.target_z;
        }
        if (sim_paused) s.flags |= omsi::online::State::paused;
        // how it goes, out of where it was: what its wheels say is not it on a hill, skidding or pushed
        const double dt = now - n.t;
        if (n.t < 0 || dt > 0.5 || std::hypot(x - n.x, y - n.y, z - n.z) > 15.0) n.vx = n.vy = n.vz = n.turn = 0;
        else if (dt > 1e-4) {
            const double k = 1.0 - std::exp(-dt / 0.06);
            n.vx += ((x - n.x) / dt - n.vx) * k, n.vy += ((y - n.y) / dt - n.vy) * k, n.vz += ((z - n.z) / dt - n.vz) * k;
            n.turn += (std::remainder(h - n.h, 360.0) / dt - n.turn) * k;
        }
        if (n.t < 0 || dt > 1e-4) n.x = x, n.y = y, n.z = z, n.h = h, n.t = now;
        coop_to_tile(static_cast<float>(x), static_cast<float>(y), s.gx, s.gy, s.x, s.y);
        s.z = static_cast<float>(z), s.heading = static_cast<float>(std::remainder(h, 360.0));
        s.vx = static_cast<float>(n.vx), s.vy = static_cast<float>(n.vy), s.vz = static_cast<float>(n.vz), s.turn = static_cast<float>(n.turn);
        coop.play().mine(s, now);
    };

    // --- the host: the hour, the weather, the cars near each ---
    auto net_rule = [&](double now) {
        auto& n = net_play;
        auto& play = coop.play();
        const auto& st = panel.imgui_state();
        omsi::online::World w;
        w.year = static_cast<std::int16_t>(st.sim_year), w.month = static_cast<std::uint8_t>((std::clamp)(st.sim_month, 1, 12)), w.day = static_cast<std::uint8_t>((std::clamp)(st.sim_day, 1, 31));
        w.hour = (std::clamp)(st.sim_hour, 0.f, 23.9999f), w.speed = st.time_running && !sim_paused ? (std::clamp)(st.time_speed, 0.f, 1000.f) : 0.f;
        w.weather = static_cast<std::uint8_t>((std::clamp)(st.weather_id, 0, 5)), w.traffic = st.ai_traffic_on;
        play.set_world(w, now);
        if (now - n.cars_t < 0.1 || !ai_traffic) return;
        n.cars_t = now;
        struct One {
            omsi::online::Car c;
            std::int32_t gx, gy;
            float x, y;
        };
        static std::vector<One> s_all;
        s_all.clear();
        char buf[1024];
        for (int i = 0, k = oo_traffic_car_count(ai_traffic); i < k; ++i) {
            std::uint64_t id = 0;
            std::int32_t mc = 0;
            float m[16];
            if (!oo_traffic_car(ai_traffic, i, &id, &mc) || !oo_traffic_car_body(ai_traffic, i, m)) continue;
            const std::size_t len = oo_traffic_car_part_file(ai_traffic, i, 0, buf, sizeof(buf));
            if (len == 0 || len >= sizeof(buf)) continue;
            const std::string file(buf, len);
            auto at = n.names.find(file);
            if (at == n.names.end()) {
                if (n.name_list.size() >= omsi::online::kNames) continue;
                at = n.names.emplace(file, static_cast<std::uint16_t>(n.name_list.size())).first;
                n.name_list.push_back(net_rel(net_upright(file)));
            }
            if (at->second >= n.names_told) continue; // (they are told its name first)
            One o{};
            o.x = m[12], o.y = m[13];
            o.c.id = static_cast<std::uint16_t>(id), o.c.model = at->second, o.c.z = m[14];
            o.c.heading = std::atan2(m[4], m[5]) * 57.2957795f;
            o.c.speed = oo_traffic_car_var(ai_traffic, i, "Velocity", 0.f) / 3.6f;
            coop_to_tile(o.x, o.y, o.gx, o.gy, o.c.x, o.c.y);
            s_all.push_back(o);
        }
        if (n.name_list.size() != n.names_told && now - n.names_t > 1.0) n.names_t = now, n.names_told = n.name_list.size(), play.set_names(n.name_list);
        for (auto& [id, p] : play.players()) {
            if (!p.plays || !p.has_state) continue;
            float px = 0.f, py = 0.f;
            coop_from_tile(p.last.gx, p.last.gy, p.last.x, p.last.y, px, py);
            std::vector<std::pair<float, const One*>> near_him;
            for (const auto& o : s_all)
                if (const float d = std::hypot(o.x - px, o.y - py); d < 600.f && std::abs(o.gx - p.last.gx) < 100 && std::abs(o.gy - p.last.gy) < 100) near_him.emplace_back(d, &o);
            const std::size_t most = (std::min)(near_him.size(), std::size_t{72});
            std::partial_sort(near_him.begin(), near_him.begin() + static_cast<std::ptrdiff_t>(most), near_him.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            std::vector<omsi::online::Car> cars;
            for (std::size_t i = 0; i < most; ++i) {
                auto c = near_him[i].second->c;
                c.dx = static_cast<std::int8_t>(near_him[i].second->gx - p.last.gx), c.dy = static_cast<std::int8_t>(near_him[i].second->gy - p.last.gy);
                cars.push_back(c);
            }
            play.set_cars(id, p.last.gx, p.last.gy, cars, now);
        }
    };
    // --- a guest: the host's hour and weather; his cars instead of one's own. As it was, afterwards ---
    auto net_obey = [&](double now, bool on) {
        auto& b = net_play.before;
        auto& st = panel.imgui_state();
        const auto* w = on ? coop.play().world() : nullptr;
        if (!w) {
            if (b.on) st.sim_hour = b.hour, st.time_running = b.run, st.time_speed = b.speed, st.sim_day = b.day, st.sim_month = b.month, st.sim_year = b.year, st.weather_id = b.weather, st.ai_traffic_on = b.traffic;
            b.on = false;
            return;
        }
        if (!b.on) b = {true, st.time_running, st.ai_traffic_on, st.sim_hour, st.time_speed, st.sim_day, st.sim_month, st.sim_year, st.weather_id};
        if (const float h = coop.play().hour_now(now); std::fabs(std::remainder(h - st.sim_hour, 24.f)) > 0.002f) st.sim_hour = h;
        st.time_running = w->speed > 0.f, st.time_speed = w->speed > 0.f ? w->speed : 1.f;
        st.sim_day = w->day, st.sim_month = w->month, st.sim_year = w->year, st.weather_id = (std::clamp)(static_cast<int>(w->weather), 0, 5);
        st.ai_traffic_on = false;
    };

    auto net_end = [&] {
        for (auto& [id, v] : net_play.vehs) net_drop(v);
        for (auto& [id, v] : net_play.cars) net_drop(v);
        net_play.vehs.clear(), net_play.cars.clear();
        net_play.mine_for = "?", net_play.mine.reset(), net_play.names.clear(), net_play.name_list.clear(), net_play.names_told = 0, net_play.t = -1;
    };
    const auto net_playing = [&] { return play_shared.on || bus_drive_active || coop_walk_active; };
    auto online_frame = [&](float dt) { // once a picture, after coop_frame_tick
        auto& n = net_play;
        auto& play = coop.play();
        const double now = omsi::coop::Session::clock();
        // (test: FEDITOR_TEST_ONLINE="host|<file for the code>" or "join|<the same file>", each with a FEDITOR_COOP_DIR of its
        //  own: two of them on one PC. They talk, look at each other, and every 3 s the log says how it goes)
        static const char* const s_test = std::getenv("FEDITOR_TEST_ONLINE");
        if (s_test && *s_test) {
            static const bool s_host = s_test[0] == 'h';
            static const std::filesystem::path s_file = omsi::utf8_to_wide(std::string(s_test).substr(5));
            static double s_from = now, s_said = now, s_wrote = now;
            static bool s_in = false;
            static int s_lines = 0;
            if (!s_in && now - s_from > (s_host ? 15.0 : 20.0)) {
                coop.give_network_consent();
                std::string err;
                if (s_host) {
                    std::filesystem::path live = cfg.workspace && !cfg.workspace->actual_dir.empty() ? map::workspace_live_map_dir(*cfg.workspace) : map::live_map_dir_from_folder(cfg.global.root);
                    if (live.empty()) live = cfg.global.root;
                    s_in = coop.host(cfg.omsi_root, live, 47321, err);
                    if (s_in) std::ofstream(s_file, std::ios::binary) << coop.invite_code("127.0.0.1");
                    log::info("online test: hosts " + std::to_string(s_in) + " " + err);
                } else if (std::ifstream f(s_file, std::ios::binary); f) {
                    std::string code((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                    if (!code.empty()) s_in = coop.join(code, cfg.omsi_root, err), log::info("online test: joins " + std::to_string(s_in) + " " + err);
                }
                s_from = now;
            }
            if (s_in && now - s_wrote > 12.0) s_wrote = now, coop.send_chat("", std::string(s_host ? "host" : "guest") + " line " + std::to_string(++s_lines));
            for (auto& [id, v] : n.vehs)
                if (v.placed && !bus_drive_active) camera.target_x = static_cast<float>(v.at.x), camera.target_y = static_cast<float>(v.at.y), camera.target_z = static_cast<float>(v.at.z) + 1.f;
            if (now - s_said > 3.0) {
                s_said = now;
                std::string t = "online test: role " + std::to_string(static_cast<int>(coop.role())) + " play " + std::to_string(play.on()) + " trouble " + std::to_string(static_cast<int>(coop.trouble())) +
                                " retrying " + std::to_string(coop.retrying()) + " version " + std::to_string(static_cast<int>(coop.version_state())) + " unread " + std::to_string(coop.unread("")) + " chat " +
                                std::to_string(coop.chat("").size()) + " users";
                for (const auto& u : coop.users()) t += " [" + u.name + " ping " + std::to_string(u.ping) + " loss " + std::to_string(u.loss) + " udp " + std::to_string(u.direct) + "]";
                for (const auto& [id, v] : n.vehs)
                    t += " veh " + std::to_string(id) + " how " + std::to_string(static_cast<int>(v.how)) + " parts " + std::to_string(v.parts.size()) + " placed " + std::to_string(v.placed) + " at " +
                         std::to_string(v.at.x) + "," + std::to_string(v.at.y) + " v " + std::to_string(v.speed);
                log::info(t + " cars " + std::to_string(n.cars.size()));
            }
        }
        if (coop.role() == omsi::coop::Role::None || !play.on()) {
            if (!n.vehs.empty() || !n.cars.empty() || n.mine_for != "?") net_end();
            net_obey(now, false);
            return;
        }
        net_tell(now);
        if (play.host() && n.share && net_playing()) net_rule(now);
        const bool guest = !play.host() && net_playing();
        net_obey(now, guest);
        bool waits = false;
        const double room = play.room_time(now);
        const auto users = coop.users();
        // the players
        for (auto& [id, v] : n.vehs) v.seen = false;
        for (auto& [id, p] : play.players()) {
            if (!p.plays || !p.has_card) continue;
            auto& v = n.vehs[id];
            v.seen = true;
            for (const auto& u : users)
                if (u.id == id) v.who = u.name, std::memcpy(v.color, u.color, sizeof(v.color));
            if (v.card != p.card.number) net_card(v, p.card, true), v.placed = false;
            if (v.what.file.empty() && v.what.parts.empty()) { // (he has none)
                v.placed = false;
                continue;
            }
            // (where he left it, it stands: who walks or looks at the map does not take it along)
            v.speed = v.turn = 0.0;
            omsi::online::Moment m;
            if (p.has_state && (p.last.flags & omsi::online::State::driving) && p.last.card == p.card.number && p.track.show(room, m) != omsi::online::Track::How::none) {
                v.at = {m.x, m.y, m.z, m.heading, m.pitch}, v.roll_deg = m.roll, v.placed = true;
                const double h = m.heading * 0.017453292519943295;
                v.speed = m.vx * std::sin(h) + m.vy * std::cos(h), v.turn = m.turn;
            }
            waits |= net_draw(v, dt);
        }
        for (auto it = n.vehs.begin(); it != n.vehs.end();)
            if (it->second.seen) ++it;
            else net_drop(it->second), it = n.vehs.erase(it);
        // the host's cars
        for (auto& [id, v] : n.cars) v.seen = false;
        if (guest)
            for (auto& [id, c] : play.cars()) {
                const auto& names = play.names().files;
                omsi::online::Moment m;
                if (c.model >= names.size() || c.track.quiet(room) > 3.0 || c.track.show(room, m) == omsi::online::Track::How::none) continue;
                auto& v = n.cars[id];
                v.seen = true;
                if (v.card != c.model) {
                    omsi::online::Card card;
                    card.number = c.model, card.file = names[c.model];
                    card.parts = {{0.f, 0.f, 0.55f, 0.85f, 2.1f, 0.35f, 0.f}, {0.f, -0.25f, 1.15f, 0.75f, 1.1f, 0.3f, 0.f}}; // (a car, for who has not that one)
                    v.color[0] = v.color[1] = v.color[2] = 0.55f;
                    net_card(v, card, false);
                }
                v.at = {m.x, m.y, m.z, m.heading, m.pitch}, v.placed = true;
                const double h = m.heading * 0.017453292519943295;
                v.speed = m.vx * std::sin(h) + m.vy * std::cos(h), v.turn = m.turn;
                waits |= net_draw(v, dt);
            }
        for (auto it = n.cars.begin(); it != n.cars.end();)
            if (it->second.seen) ++it;
            else net_drop(it->second), it = n.cars.erase(it);
        if (waits && !panel.imgui_state().ai_traffic_on) ai_traffic_pump_protos(2.0); // (with traffic of one's own it does it)
        // solid: the bus is told again where they are as they move
        if (n.hit && bus_drive_active && omsi_bus && now - n.boxes_t > 0.1) {
            bool moved = false;
            const auto look = [&](NetVeh& v) {
                if (!v.placed || std::hypot(v.at.x - omsi_bus->x, v.at.y - omsi_bus->y) > 40.0 || std::hypot(v.at.x - v.boxed[0], v.at.y - v.boxed[1]) < 0.3) return;
                v.boxed = {v.at.x, v.at.y}, moved = true;
            };
            for (auto& [id, v] : n.vehs) look(v);
            for (auto& [id, v] : n.cars) look(v);
            if (moved) omsi_bus->obst_age = 1e9f, n.boxes_t = now;
        }
    };
    // what the bus runs into (mod_omsi_bus asks, gathering its obstacles)
    online_boxes = [&](std::vector<OoBox>& out, double x, double y) {
        if (!net_play.hit) return;
        std::int64_t id = -2000;
        const auto put = [&](const NetVeh& v) {
            --id;
            if (!v.placed || std::hypot(v.at.x - x, v.at.y - y) > 60.0) return;
            const double h = v.at.heading * 0.017453292519943295, s = std::sin(h), c = std::cos(h);
            for (const auto& p : v.what.parts)
                out.push_back(OoBox{v.at.x + p.x * c + p.y * s, v.at.y - p.x * s + p.y * c, p.hx, p.hy, h + p.turn * 0.017453292519943295, v.at.z + (std::max)(0.2f, p.z - p.hz), v.at.z + p.z + p.hz, id, 0.f, 0.f});
        };
        for (const auto& [n, v] : net_play.vehs) put(v);
        for (const auto& [n, v] : net_play.cars) put(v);
    };
    // the avatars of always: none for who drives, and without jumps for who walks
    online_stand = [&](int id, float& x, float& y, float& z, float& yaw) {
        auto& play = coop.play();
        const auto it = play.on() ? play.players().find(id) : play.players().end();
        if (it == play.players().end() || !it->second.has_state) return 0;
        auto& p = it->second;
        if (p.last.flags & omsi::online::State::driving) return 2;
        omsi::online::Moment m;
        if (!(p.last.flags & omsi::online::State::walking) || p.track.show(play.room_time(omsi::coop::Session::clock()), m) == omsi::online::Track::How::none) return 0;
        x = static_cast<float>(m.x), y = static_cast<float>(m.y), z = static_cast<float>(m.z), yaw = static_cast<float>(m.heading * 0.017453292519943295);
        return 1;
    };
    // who it is, and which vehicle when it is not seen with its own model
    auto online_tags = [&] {
        namespace i18n = omsi::ui::i18n;
        if (!net_play.tags || net_play.vehs.empty()) return;
        float mx = 0.f, my = 0.f, fw = 1.f, fh = 1.f, wvp[16]{};
        input::cursor_to_framebuffer(window, mx, my, fw, fh);
        camera.build_world_view_proj(fh > 0.f ? fw / fh : 1.6f, wvp);
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        for (const auto& [id, v] : net_play.vehs) {
            const double away = std::hypot(v.at.x - ex, v.at.y - ey);
            if (!v.placed || away > 400.0) continue;
            float top = 2.f, sx = 0.f, sy = 0.f;
            for (const auto& p : v.what.parts) top = (std::max)(top, p.z + p.hz);
            if (!world_to_screen(static_cast<float>(v.at.x), static_cast<float>(v.at.y), static_cast<float>(v.at.z) + top + 0.6f, 0.f, 0.f, fw, fh, wvp, sx, sy)) continue;
            const ImVec2 p(sx * disp.x / (std::max)(1.f, fw), sy * disp.y / (std::max)(1.f, fh));
            std::string under;
            if (v.how != omsi::online::Match::same && v.known) under = (v.how == omsi::online::Match::other ? std::string(i18n::tr_lit("Otra versión")) : std::string(i18n::tr_lit("No lo tenés"))) + ": " + v.what.name;
            const ImVec2 a = ImGui::CalcTextSize(v.who.c_str()), b = ImGui::CalcTextSize(under.c_str());
            const float w = (std::max)(a.x, under.empty() ? 0.f : b.x), h = a.y + (under.empty() ? 0.f : b.y);
            const ImVec2 q(p.x - w * 0.5f, p.y - h);
            dl->AddRectFilled(ImVec2(q.x - 6.f, q.y - 3.f), ImVec2(q.x + w + 6.f, q.y + h + 3.f), IM_COL32(0, 0, 0, 165), 5.f);
            dl->AddText(ImVec2(p.x - a.x * 0.5f, q.y), ImGui::ColorConvertFloat4ToU32(ImVec4(v.color[0], v.color[1], v.color[2], 1.f)), v.who.c_str());
            if (!under.empty()) dl->AddText(ImVec2(p.x - b.x * 0.5f, q.y + a.y), IM_COL32(230, 230, 230, 255), under.c_str());
        }
    };
