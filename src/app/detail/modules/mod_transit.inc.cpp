    // (included by mod_story.inc.cpp, after mod_ride and before mod_phone.) By public transport: which line gets there, where it
    // stops and how far there is to walk (omsi/trip_planner.hpp), the steps of the way chosen, and the traffic's own buses ridden
    // as a passenger: E beside one with its doors open, E again at a stop.
    struct TransitNet {
        omsi::trip::Network net; // metres of the world (tile_ox, tile_oy added)
        std::string map;
        std::uint64_t generation = 0;
    };
    struct Transit {
        std::future<std::shared_ptr<TransitNet>> reading;
        std::shared_ptr<TransitNet> net;
        std::future<omsi::trip::Answer> asking;
        omsi::trip::Answer answer;
        int at = 0;              // 1 a place was said, 2 the ways there, 3 on one's way
        std::string to;
        double to_x = 0.0, to_y = 0.0;
        float to_z = 0.f;
        omsi::trip::Option way;
        std::size_t leg = 0;
        bool warned = false;
        // on board
        std::uint64_t bus = 0;
        float seat[3] = {};
        bool seated = false;
        double since = 0.0;
        bool e_was = false;
        int goal_leg = -1;
    } transit;
    // Where the stops are, from their tiles: [object] blocks only, which is how nearly every map has them
    auto transit_read = [&]() {
        auto& tm = omsi::tt::global_tt_man();
        const std::string map = story_u8(cfg.global.root);
        if (transit.reading.valid() || !tm.ensure_loaded(cfg.global.root) || !tm.loaded) return;
        if (transit.net && transit.net->map == map && transit.net->generation == tm.generation) return;
        transit.net.reset();
        struct Tile {
            std::filesystem::path file;
            float x = 0.f, y = 0.f;
            std::unordered_set<std::int32_t> ids;
        };
        std::unordered_map<std::int32_t, Tile> tiles;
        const auto add = [&](std::int32_t tile, std::int32_t id) {
            if (tile < 0 || static_cast<std::size_t>(tile) >= cfg.global.tiles.size()) return;
            auto& t = tiles[tile];
            if (t.ids.empty()) {
                const auto& g = cfg.global.tiles[static_cast<std::size_t>(tile)];
                const auto [rx, ry] = tile_rel(g.grid_x, g.grid_y);
                t.file = g.tile_path, t.x = rx + tile_ox, t.y = ry + tile_oy;
            }
            t.ids.insert(id);
        };
        std::unordered_set<std::int32_t> listed;
        for (const auto& b : tm.data.busstops) add(b.tile_index, b.object_id), listed.insert(b.object_id);
        for (const auto& tr : tm.data.trips)
            for (const auto& s : tr.stations)
                if (!listed.count(s.object_id)) add(s.tile_index, s.object_id);
        transit.reading = std::async(std::launch::async, [data = tm.data, tiles = std::move(tiles), map, gen = tm.generation] {
            auto out = std::make_shared<TransitNet>();
            out->map = map, out->generation = gen;
            std::vector<omsi::trip::Place> places;
            for (const auto& [i, t] : tiles) {
                std::unordered_set<std::int32_t> left = t.ids;
                std::ifstream f(t.file, std::ios::binary);
                std::string raw((std::istreambuf_iterator<char>(f)), {}), s;
                if (raw.size() > 1 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE) {
                    s.reserve(raw.size() / 2); // (only the numbers and the tags are looked at)
                    for (std::size_t k = 2; k + 1 < raw.size(); k += 2) s.push_back(raw[k + 1] ? '?' : raw[k]);
                } else s.swap(raw);
                for (std::size_t p = s.find("[object]"); p != std::string::npos && !left.empty(); p = s.find("[object]", p + 8)) {
                    // flags, file, id, x, y, z
                    std::size_t q = s.find('\n', p);
                    double v[6]{};
                    bool ok = q != std::string::npos;
                    for (int k = 0; k < 6 && ok; ++k) {
                        if (k != 1) v[k] = std::strtod(s.c_str() + q + 1, nullptr);
                        if (k == 2 && !left.count(static_cast<std::int32_t>(v[2]))) ok = false;
                        q = s.find('\n', q + 1);
                        ok = ok && (q != std::string::npos || k == 5);
                    }
                    if (!ok) continue;
                    left.erase(static_cast<std::int32_t>(v[2]));
                    places.push_back({static_cast<std::int64_t>(v[2]), t.x + static_cast<float>(v[3]), t.y + static_cast<float>(v[4]), static_cast<float>(v[5]), true});
                }
                for (const auto id : left) places.push_back({id, t.x + 150.f, t.y + 150.f, 0.f, false});
            }
            out->net = omsi::trip::build(data, places);
            return out;
        });
    };
    auto transit_ask = [&]() {
        auto& r = transit;
        if (!r.net || r.asking.valid()) return;
        omsi::trip::Query q;
        q.from[0] = walk.x + tile_ox, q.from[1] = walk.y + tile_oy;
        q.to[0] = static_cast<float>(r.to_x), q.to[1] = static_cast<float>(r.to_y);
        q.at_s = panel.imgui_state().sim_hour * 3600.0;
        r.asking = std::async(std::launch::async, [net = r.net, q] { return omsi::trip::plan(net->net, q); });
    };
    auto transit_to = [&](double wx, double wy, float z, const std::string& name) {
        auto& r = transit;
        r.to_x = wx, r.to_y = wy, r.to_z = z, r.to = name;
        r.at = 1, r.answer = {}, r.leg = 0;
    };
    auto transit_stop = [&]() {
        transit.at = 0, transit.way = {}, transit.leg = 0, transit.goal_leg = -1;
        if (story.nav) story.nav = false, story_shared.goal = false;
    };
    auto transit_take = [&](const omsi::trip::Option& o) {
        transit.way = o, transit.leg = 0, transit.at = 3, transit.warned = false, transit.goal_leg = -1;
    };
    const auto transit_clock = [](double s) {
        char b[16];
        const int m = static_cast<int>(s / 60.0) % 1440;
        std::snprintf(b, sizeof(b), "%02d:%02d", m / 60, m % 60);
        return std::string(b);
    };
    // The body of the bus one rides, as this picture has it
    auto transit_body = [&](XMFLOAT4X4& m) {
        const auto it = ai_traffic_cars.find(transit.bus);
        if (!transit.bus || it == ai_traffic_cars.end() || it->second.drawn.empty()) return false;
        m = it->second.drawn[0];
        return true;
    };
    auto transit_off = [&]() {
        namespace i18n = omsi::ui::i18n;
        auto& r = transit;
        XMFLOAT4X4 m{};
        // (out by the door that is open, else by the kerb's side)
        float best = 1e9f, ox = 0.f, oy = 0.f;
        if (transit_body(m)) {
            const auto side = refuse_out(m, 2.3f, 2.f, 0.f);
            ox = side.x, oy = side.y;
            static std::vector<float> s_doors(8 * 128);
            const std::size_t n = ai_traffic ? oo_traffic_doors(ai_traffic, s_doors.data(), 128) : 0;
            for (std::size_t k = 0; k < n; ++k) {
                const float* d = &s_doors[k * 8];
                const auto q = refuse_in(m, d[0], d[1], d[2]);
                const float off = std::hypot(d[0] - walk.x, d[1] - walk.y);
                if (std::fabs(q.x) > 2.2f || std::fabs(q.y) > 12.f || off >= best) continue;
                const auto out = refuse_out(m, q.x + std::copysign(1.1f, q.x), q.y, 0.f);
                best = off, ox = out.x, oy = out.y;
            }
            walk.x = ox, walk.y = oy, walk.z = coop_ground(ox, oy, m._43 + 1.5f);
        }
        walk_ride = nullptr, walk.vx = walk.vy = walk.vz = 0.f;
        r.bus = 0, ai_ride_id = 0, r.seated = false;
        play_shared.riding = ride.at > 0 && ride.at < 5;
        story.line_moved = story.line_at == 1;
    };
    auto transit_on = [&](std::uint64_t id, double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = transit;
        const double fare = story.on ? 1.5 : 0.0;
        if (story.on && story.money < fare) return story_note(i18n::tr_lit("No te alcanza la plata para el boleto."), 2);
        if (story.on) story.money -= fare, story.dirty = true;
        r.bus = id, ai_ride_id = id, r.since = now, r.seated = false;
        r.seat[0] = 0.f, r.seat[1] = 0.f, r.seat[2] = 0.75f; // (the aisle, until its own places are read)
        walk_ride = [&](float p[3], float& h) {
            XMFLOAT4X4 m{};
            if (!transit_body(m)) return false;
            const auto at = refuse_out(m, transit.seat[0], transit.seat[1], transit.seat[2]);
            p[0] = at.x, p[1] = at.y, p[2] = at.z, h = std::atan2(m._21, m._22);
            return true;
        };
        play_shared.riding = true;
        log::info("transit: on board of " + std::to_string(id));
    };
    auto transit_tick = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = transit;
        if (r.reading.valid() && r.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            r.net = r.reading.get();
            log::info("transit: " + std::to_string(r.net->net.stops.size()) + " stops, " + std::to_string(r.net->net.patterns.size()) + " ways");
        }
        if (r.at == 1) {
            transit_read();
            if (r.net && !r.asking.valid()) transit_ask();
            if (r.asking.valid() && r.asking.wait_for(std::chrono::seconds(0)) == std::future_status::ready) r.answer = r.asking.get(), r.at = 2;
        }
        const bool e = play_shared.on && !play_shared.near_use && coop_walk_active && !play_shared.menu && !story.phone && !ImGui::GetIO().WantTextInput && glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS;
        const bool tap = e && !r.e_was;
        r.e_was = e;
        if (r.bus) {
            XMFLOAT4X4 m{};
            OoBusInfo bi{};
            if (!coop_walk_active || !ai_traffic || !transit_body(m) || !oo_traffic_bus_info(ai_traffic, r.bus, &bi)) return transit_off();
            play_shared.riding = true;
            if (!r.seated) // its places, as its own passenger cameras have them
                for (int i = 0, n = oo_traffic_car_count(ai_traffic); i < n; ++i) {
                    std::uint64_t id = 0;
                    int meshes = 0;
                    char part[1024]{};
                    if (!oo_traffic_car(ai_traffic, i, &id, &meshes) || id != r.bus) continue;
                    bool reading = false;
                    const auto* doc = oo_traffic_car_part_file(ai_traffic, i, 0, part, sizeof(part)) ? ai_bus_doc(part, reading) : nullptr;
                    if (reading) break;
                    r.seated = true;
                    if (doc && !doc->passenger_cameras.empty()) {
                        const auto& c = doc->passenger_cameras[static_cast<std::size_t>(story_random(0.0, static_cast<double>(doc->passenger_cameras.size()) - 0.01))];
                        r.seat[0] = c.pos_x, r.seat[1] = c.pos_y, r.seat[2] = c.pos_z - 1.62f;
                        walk.yaw = std::atan2(m._21, m._22) + c.yaw_deg / 57.29578f, walk.pitch = -0.05f;
                    }
                    break;
                }
            const omsi::trip::Leg* leg = r.at == 3 && r.leg < r.way.legs.size() && !r.way.legs[r.leg].walk ? &r.way.legs[r.leg] : nullptr;
            const double to_go = leg ? std::hypot(m._41 + tile_ox - leg->b[0], m._42 + tile_oy - leg->b[1]) : 1e9;
            if (leg && !r.warned && to_go < (leg->exact ? 220.0 : 400.0)) {
                r.warned = true;
                story_note(std::string(i18n::tr_lit("Bajate en la próxima")) + ": " + leg->to, 1);
            }
            if (bi.phase == 4 && now - r.since > 5.0) {
                story_note(i18n::tr_lit("Fin del recorrido: todos abajo."));
                if (leg) ++r.leg;
                return transit_off();
            }
            if (tap && now - r.since > 1.0) {
                if (!bi.doors_open) return story_note(i18n::tr_lit("Esperá a que pare y abra las puertas."), 2);
                if (leg) {
                    if (to_go < (leg->exact ? 90.0 : 320.0)) ++r.leg;
                    else r.at = 1; // (somewhere else: how from here)
                }
                transit_off();
            }
            return;
        }
        if (ai_ride_id) ai_ride_id = 0;
        if (!coop_walk_active) return;
        // beside a bus with its doors open
        if (tap && ai_traffic && !ride.at && !refuse.at && !tow.at) {
            std::uint64_t id = 0;
            float best = 3.2f;
            static std::vector<float> s_doors(8 * 128);
            const std::size_t n = oo_traffic_doors(ai_traffic, s_doors.data(), 128);
            for (const auto& b : ai_service_buses) {
                OoBusInfo bi{};
                XMFLOAT4X4 m{};
                const auto it = ai_traffic_cars.find(b.id);
                if (it == ai_traffic_cars.end() || it->second.drawn.empty() || !oo_traffic_bus_info(ai_traffic, b.id, &bi) || !bi.doors_open) continue;
                m = it->second.drawn[0];
                if (std::hypot(m._41 - walk.x, m._42 - walk.y) > 20.f) continue;
                for (std::size_t k = 0; k < n; ++k) {
                    const float* d = &s_doors[k * 8];
                    const auto q = refuse_in(m, d[0], d[1], d[2]);
                    const float off = std::hypot(d[0] - walk.x, d[1] - walk.y);
                    if (std::fabs(q.x) < 2.2f && std::fabs(q.y) < 12.f && off < best) best = off, id = b.id;
                }
            }
            if (id) return ride.hail = -1.0, transit_on(id, now);
        }
        if (r.at != 3) return;
        // the steps on foot, each with its goal on the minimap
        if (r.leg >= r.way.legs.size()) {
            story_note(std::string(i18n::tr_lit("Llegaste")) + ": " + r.to, 1);
            return transit_stop();
        }
        const auto& leg = r.way.legs[r.leg];
        const float* goal = leg.walk ? leg.b : leg.a; // (a bus to wait for: at its stop)
        const bool last = leg.walk && r.leg + 1 == r.way.legs.size();
        const double gx = last ? r.to_x : goal[0], gy = last ? r.to_y : goal[1];
        if (r.goal_leg != static_cast<int>(r.leg) && story.job == StoryJob::None && story.line_at != 1) {
            r.goal_leg = static_cast<int>(r.leg), r.warned = false;
            story_goal(gx, gy, last ? r.to_z : goal[2], last ? r.to : leg.walk ? leg.to : leg.from);
            story.nav = true;
        }
        if (leg.walk && std::hypot(walk.x + tile_ox - gx, walk.y + tile_oy - gy) < (last || leg.exact ? 14.0 : 60.0)) {
            ++r.leg;
            if (r.leg < r.way.legs.size()) {
                const auto& b = r.way.legs[r.leg];
                story_note(std::string(i18n::tr_lit("Esperá acá la línea")) + " " + b.line + "  > " + b.terminus + "  " + transit_clock(b.start_s), 1);
            }
        }
    };
    // (after the traffic has put its buses where this picture has them: whoever rides one goes with it, exactly)
    transit_pin = [&]() {
        XMFLOAT4X4 m{};
        if (!transit.bus || !coop_walk_active || !walk_ride || !transit_body(m)) return;
        const auto at = refuse_out(m, transit.seat[0], transit.seat[1], transit.seat[2]);
        const float dx = at.x - walk.x, dy = at.y - walk.y, dz = at.z - walk.z;
        if (std::hypot(dx, dy) > 30.f) return;
        walk.x = at.x, walk.y = at.y, walk.z = at.z;
        player_body.x = at.x, player_body.y = at.y, player_body.z = at.z;
        camera.target_x += dx, camera.target_y += dy, camera.target_z += dz;
    };
    auto transit_draw = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = transit;
        (void)now;
        if ((r.at != 3 && !r.bus) || !coop_walk_active || ride.at) return;
        ImGui::SetNextWindowPos(ImVec2(story_corner().x, story_corner().y + ImGui::GetFontSize() * 8.4f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(260.f, 0.f), ImVec2(360.f, 400.f));
        if (ImGui::Begin("##story_transit", nullptr, kStoryCard)) {
            const omsi::trip::Leg* leg = r.at == 3 && r.leg < r.way.legs.size() ? &r.way.legs[r.leg] : nullptr;
            if (r.bus && leg && !leg->walk) {
                XMFLOAT4X4 m{};
                ImGui::TextWrapped("%s: %s", i18n::tr_lit("Te bajás en"), omsi::text::on_screen(leg->to).c_str());
                if (transit_body(m)) ImGui::TextDisabled("%s", story_dist_text(std::hypot(m._41 + tile_ox - leg->b[0], m._42 + tile_oy - leg->b[1])).c_str());
            } else if (r.bus) ImGui::TextUnformatted(i18n::tr_lit("Viajando en colectivo"));
            else if (leg && leg->walk) ImGui::TextWrapped("%s: %s", i18n::tr_lit("Caminá hasta"), omsi::text::on_screen(leg->to.empty() ? r.to : leg->to).c_str());
            else if (leg) {
                ImGui::TextWrapped("%s %s  > %s", i18n::tr_lit("Línea"), leg->line.c_str(), omsi::text::on_screen(leg->terminus).c_str());
                ImGui::TextDisabled("%s  %s", transit_clock(leg->start_s).c_str(), i18n::tr_lit("E junto a la puerta para subir"));
            }
            if (r.bus) ImGui::TextDisabled("%s", i18n::tr_lit("E para bajar en una parada"));
        }
        ImGui::End();
    };
