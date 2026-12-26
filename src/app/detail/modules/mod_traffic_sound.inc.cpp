    // ===== What the AI traffic's sounds need from the map (ffi traffic_audio.rs) ================================
    // How wet the road is, whether the camera sits in the bus and how shut that is, the buildings a car can be
    // behind and the cobbled streets. The sounds run in the traffic's own step and the mixing in the sound card's;
    // this only hands over plain numbers, and looks round the camera a slice of the map a frame (0.3 ms).
    struct TrafficSoundMap {
        std::vector<float> walls, rough; // 7 floats a building, 4 a piece of street (see oo_vehicle.h)
        float cx = 1e30f, cy = 1e30f;    // gathered round here
        std::size_t obj = 0, spl = 0;    // looked at so far
        std::size_t nobj = 0, nspl = 0;
        double next = 0.0;
        bool busy = false;
        float street = 0.f;
    } traffic_snd;
    // how rough a street (.sli) or a crossing (.sco) is to drive on, by its file name: cobbles 1, dirt and gravel
    // half, 0 anything smooth; not the pavements beside it, which are paved the same way
    auto traffic_sound_roughness = [](const std::filesystem::path& file) -> float {
        std::string n = omsi::path_text(file.stem());
        for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto has = [&](std::initializer_list<const char*> words) {
            return std::any_of(words.begin(), words.end(), [&](const char* w) { return n.find(w) != std::string::npos; });
        };
        if (has({"gehweg", "vereda", "sidewalk", "bordstein", "buergersteig", "radweg", "fussweg", "cordon"})) return 0.f;
        if (has({"adoquin", "kopfstein", "pflaster", "cobble", "empedrado"})) return 1.f;
        return has({"_tierra", "schotter", "feldweg", "gravel", "ripio"}) ? 0.55f : 0.f;
    };
    auto traffic_sound_frame = [&](float dt) {
        if (!ai_sim) return; // (what is called here has a lock of its own: a tick may be under way)
        auto& s = traffic_snd;
        // (as the bus's road: wet a while after the rain starts, dry a few minutes after it stops)
        const float want = bus_weather_rate > 0.01f ? (bus_weather_type > 1.5f ? 2.f : 1.f) : 0.f;
        const float rate = want > s.street ? 1.f / 30.f : 1.f / 240.f;
        s.street += (std::clamp)(want - s.street, -rate * dt, rate * dt);
        const bool in_cab = omsi_bus && bus_drive_active && (bus_cam_mode == 1 || bus_cam_mode == 3);
        oo_traffic_sound_place(s.street, in_cab ? 1.f : 0.f, in_cab ? bus_var(*omsi_bus, "Snd_OutsideVol", 0.15f) : 1.f);

        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        const double now = glfwGetTime();
        if (!s.busy) {
            const bool same = s.nobj == edit_objects.size() && s.nspl == edit_splines.size();
            if (now < s.next || (same && std::fabs(ex - s.cx) < 40.f && std::fabs(ey - s.cy) < 40.f)) return;
            s.busy = true;
            s.cx = ex;
            s.cy = ey;
            s.obj = s.spl = 0;
            s.nobj = edit_objects.size();
            s.nspl = edit_splines.size();
            s.walls.clear();
            s.rough.clear();
        }
        constexpr float kReach = 230.f;
        constexpr std::size_t kMostWalls = 1500;
        const auto t0 = std::chrono::steady_clock::now();
        const auto late = [&t0] { return std::chrono::steady_clock::now() - t0 > std::chrono::microseconds(300); };
        for (; s.obj < edit_objects.size(); ++s.obj) {
            if ((s.obj & 63) == 0 && late()) return; // (goes on here next frame)
            const auto& o = edit_objects[s.obj];
            if (std::fabs(o.position.x - s.cx) > kReach || std::fabs(o.position.y - s.cy) > kReach) continue;
            const auto* sco = sco::peek_sco(o.sco_path); // (never read from the disk here)
            if (!sco || sco->tree.valid || sco->only_editor_mesh) continue;
            if (sco->has_path) {
                if (const float k = traffic_sound_roughness(o.sco_path); k > 0.f)
                    s.rough.insert(s.rough.end(), {o.position.x, o.position.y, 14.f, k});
                continue;
            }
            // a building: tall and thick enough to stand between a car and the ear
            if (!sco->has_boundingbox || !sco->fixed || sco->surface || s.walls.size() >= kMostWalls * 7) continue;
            const float w = sco->bbox_w, l = sco->bbox_l, h = sco->bbox_h;
            if (h < 2.5f || (std::max)(w, l) < 4.f || (std::min)(w, l) < 1.5f || (std::max)(w, l) > 300.f) continue;
            const float tz = sco::skip_terrain_add(*sco) ? 0.f : sample_terrain_editor_xy(o.position.x, o.position.y);
            const float bb[6] = {w, l, h, sco->bbox_off_x, sco->bbox_off_y, sco->bbox_off_z};
            const auto b = omsi::vehicle::Obb::from_box(
                bb, omsi::vehicle::Vec3d{o.position.x, o.position.y, o.position.z + tz}, o.rotation_deg.x);
            s.walls.insert(s.walls.end(), {static_cast<float>(b.center.x), static_cast<float>(b.center.y), w * 0.5f, l * 0.5f,
                                           static_cast<float>(o.rotation_deg.x), static_cast<float>(b.z0), static_cast<float>(b.z1)});
        }
        for (; s.spl < edit_splines.size(); ++s.spl) {
            if ((s.spl & 63) == 0 && late()) return;
            const auto& sp = edit_splines[s.spl];
            if (std::fabs(sp.position.x - s.cx) > kReach + sp.length || std::fabs(sp.position.y - s.cy) > kReach + sp.length) continue;
            const float k = traffic_sound_roughness(sp.sli_path);
            if (k <= 0.f) continue;
            for (float t = 0.f; t <= sp.length; t += 5.f) {
                const auto at = spline::evaluate_spline(sp, t);
                s.rough.insert(s.rough.end(), {static_cast<float>(at.x), static_cast<float>(at.y), 6.f, k});
            }
        }
        oo_traffic_sound_map(s.walls.data(), s.walls.size() / 7, s.rough.data(), s.rough.size() / 4);
        s.busy = false;
        s.next = now + 1.5; // (while tiles stream in, not over and over)
    };
