// The quick speed test: a short flight over the open map with the heavy things on (traffic, the sun moving, rain, a
// moment of night), once per quality preset, at most three. All it changes is put back when it ends, however it ends.
// Included in run_map_editor_app just before the frame loop. The interface is in ui/detail/ask_dialogs.inc.cpp.
struct SpeedTestRun {
    enum class Phase { Idle, Settle, Measure } phase = Phase::Idle;
    // what it changes, as it was
    input::LunaCamera camera{};
    map::EditorUiSettings settings{};
    omsi::GraphicsSettings gfx{};
    bool sun_shadows = false, shaft_plus = false, fog = false, wet = false, parked = false, animations = false, tex_limit = false;
    std::uint32_t shadow_size = 0;
    float shadow_distance = 0.f;
    bool traffic = false, time_running = false, options_open = false, vsync = false;
    int traffic_cars = 0, weather = 0;
    float hour = 0.f, time_speed = 1.f;
    int tile_radius = 1;
    float visual_radius = 0.f, cpu_radius = 0.f;
    // the run
    double t_begin = 0.0, t_phase = 0.0, t_last = 0.0, t_calm = 0.0, t_shown = 0.0;
    float cx = 0.f, cy = 0.f, cz = 0.f;
    std::vector<float> all, calm; // ms of each frame; calm = with nothing loading
    std::map<std::string, int> slow; // frames of more than 16.7 ms, by what took longest in them
    float worst = 0.f;               // ms of the longest frame, and what took it
    std::string worst_by;
    std::vector<ui::SpeedTest::Try> tries;
    int again = -1; // the preset flown a second time
} speed_run;

constexpr double kSpeedMeasure = 5.0;     // s of flight per preset
constexpr double kSpeedDrop = 1.0;        // s after a change that do not count
constexpr double kSpeedWaitFirst = 10.0;  // s at most for the map to finish loading, the first time...
constexpr double kSpeedWaitNext = 5.0;    // ...and after a change of preset
constexpr double kSpeedMost = 60.0;       // s in all, whatever happens
constexpr int kSpeedTries = 3;

// Everything as it was before the test. Safe at any moment, also once the loop has ended.
auto speed_test_restore = [&]() {
    if (speed_run.phase == SpeedTestRun::Phase::Idle) return;
    speed_run.phase = SpeedTestRun::Phase::Idle;
    auto& st = panel.imgui_state();
    const bool textures = st.tex_max_256 != speed_run.tex_limit || st.gfx.tex_edge != speed_run.gfx.tex_edge;
    camera = speed_run.camera;
    camera.reset_mouse();
    editor_ui_settings = speed_run.settings;
    st.gfx = speed_run.gfx;
    st.show_sun_shadows = speed_run.sun_shadows;
    st.shaft_plus = speed_run.shaft_plus;
    st.fog_enabled = speed_run.fog;
    st.wet_roads = speed_run.wet;
    st.parked_cars_on = speed_run.parked;
    st.ui_animations = speed_run.animations;
    st.tex_max_256 = speed_run.tex_limit;
    st.shadow_map_size = speed_run.shadow_size;
    st.shadow_distance_m = speed_run.shadow_distance;
    st.ai_traffic_on = speed_run.traffic;
    st.ai_traffic_cars = speed_run.traffic_cars;
    st.weather_id = speed_run.weather;
    st.sim_hour = speed_run.hour;
    st.time_running = speed_run.time_running;
    st.time_speed = speed_run.time_speed;
    st.options_editor_open = speed_run.options_open;
    editor_tile_radius = speed_run.tile_radius;
    editor_visual_radius_m = speed_run.visual_radius;
    editor_cpu_radius_m = speed_run.cpu_radius;
    renderer.set_vsync(speed_run.vsync);
    ui::reapply_graphics(panel, editor_ui_settings, textures);
    ui::g_speed_test.running = false;
    omsi::g_ui_prefs_frozen = false;
};

auto speed_test_try = [&](const int q) {
    ui::g_speed_test.quality = q;
    ui::apply_quality(panel, editor_ui_settings, q);
    panel.imgui_state().ai_traffic_on = true;
    speed_run.phase = SpeedTestRun::Phase::Settle;
    speed_run.t_phase = speed_run.t_calm = glfwGetTime();
    speed_run.all.clear();
    speed_run.calm.clear();
    speed_run.slow.clear();
    speed_run.worst = 0.f;
};

// A flight's frame times in one line: the average, the 1 %, the 0.1 % and the lowest in fps, and how many frames were
// too long for 144 and for 60 Hz. (The 1 %: the average of the slowest hundredth of the frames.)
struct SpeedFigures {
    float avg = 0.f, low1 = 0.f, low01 = 0.f, lowest = 0.f;
    int over_6_9 = 0, over_16_7 = 0;
};
auto speed_test_figures = [](std::vector<float> v) {
    SpeedFigures f;
    if (v.empty()) return f;
    std::sort(v.begin(), v.end(), std::greater<float>());
    const auto fps = [&](const std::size_t n) {
        double sum = 0.0;
        for (std::size_t i = 0; i < n; ++i) sum += v[i];
        return sum > 0.0 ? static_cast<float>(1000.0 * static_cast<double>(n) / sum) : 0.f;
    };
    f.avg = fps(v.size());
    f.low1 = fps((std::max)(std::size_t{1}, v.size() / 100));
    f.low01 = fps((std::max)(std::size_t{1}, v.size() / 1000));
    f.lowest = fps(1);
    for (const float x : v) {
        f.over_6_9 += x > 6.95f;
        f.over_16_7 += x > 16.7f;
    }
    return f;
};

auto speed_test_start = [&]() {
    auto& t = ui::g_speed_test;
    auto& st = panel.imgui_state();
    t.request = t.cancel = t.finished = t.measured = t.good = false;
    t.tries.clear();
    t.refused.clear();
    if (cfg.beamng || bus_drive_active || coop_walk_active || coop.role() != omsi::coop::Role::None || edit_mode != EditMode::None ||
        sco_path_edit.active || save_job_active || camera.fly_mode || omsi::ui::map_hub::route_preview_is_open()) {
        t.refused = omsi::ui::i18n::tr_lit("La prueba de velocidad necesita el editor libre: terminá lo que estás haciendo (manejar, editar un cruce, guardar, una sala) y probá de nuevo.");
        panel.set_status(t.refused);
        log::info("BENCH_REFUSED");
        return;
    }
    speed_run = {};
    speed_run.camera = camera;
    speed_run.settings = editor_ui_settings;
    speed_run.gfx = st.gfx;
    speed_run.sun_shadows = st.show_sun_shadows;
    speed_run.shaft_plus = st.shaft_plus;
    speed_run.fog = st.fog_enabled;
    speed_run.wet = st.wet_roads;
    speed_run.parked = st.parked_cars_on;
    speed_run.animations = st.ui_animations;
    speed_run.tex_limit = st.tex_max_256;
    speed_run.shadow_size = st.shadow_map_size;
    speed_run.shadow_distance = st.shadow_distance_m;
    speed_run.traffic = st.ai_traffic_on;
    speed_run.traffic_cars = st.ai_traffic_cars;
    speed_run.weather = st.weather_id;
    speed_run.hour = st.sim_hour;
    speed_run.time_running = st.time_running;
    speed_run.time_speed = st.time_speed;
    speed_run.options_open = st.options_editor_open;
    speed_run.vsync = renderer.vsync();
    speed_run.tile_radius = editor_tile_radius;
    speed_run.visual_radius = editor_visual_radius_m;
    speed_run.cpu_radius = editor_cpu_radius_m;

    // the densest 100 m square within 300 m of the camera: there the flight goes round
    speed_run.cx = camera.target_x;
    speed_run.cy = camera.target_y;
    speed_run.cz = camera.target_z;
    if (!stream_busy()) {
        std::map<std::pair<int, int>, int> cells;
        const auto add = [&](const float x, const float y) {
            const float dx = x - camera.target_x, dy = y - camera.target_y;
            if (dx * dx + dy * dy < 300.f * 300.f) ++cells[{static_cast<int>(std::floor(x / 100.f)), static_cast<int>(std::floor(y / 100.f))}];
        };
        for (const auto& o : edit_objects) add(o.position.x, o.position.y);
        for (const auto& s : edit_splines) add(s.position.x, s.position.y);
        int most = 0;
        for (const auto& [c, n] : cells)
            if (n > most) {
                most = n;
                speed_run.cx = (static_cast<float>(c.first) + 0.5f) * 100.f;
                speed_run.cy = (static_cast<float>(c.second) + 0.5f) * 100.f;
            }
    }
    omsi::g_ui_prefs_frozen = true;
    t.running = t.block_keys = true;
    t.progress = t.fps = 0.f;
    st.options_editor_open = false;
    st.time_running = false;
    camera.orthographic = false;
    renderer.set_vsync(false);
    speed_run.t_begin = speed_run.t_last = glfwGetTime();
    camera.target_x = speed_run.cx; // (the tiles are loaded round it)
    camera.target_y = speed_run.cy;
    speed_test_try(ui::recommended_for_this_pc());
    log::info("BENCH start quality=" + std::to_string(t.quality));
};

// Where the flight is at u (0..1): fast round the densest spot near the ground, a quick look round, high and wide.
// The clock runs a whole day in it, with some rain and a moment of night.
auto speed_test_pose = [&](const float u) {
    auto& st = panel.imgui_state();
    constexpr float kTurn = 6.2831853f;
    float x = speed_run.cx, y = speed_run.cy, up = 2.f;
    if (u < 0.58f) {
        const float a = u / 0.58f * kTurn * 0.9f;
        x += 80.f * std::cos(a);
        y += 80.f * std::sin(a);
        camera.radius = 28.f;
        camera.phi = 1.36f;
        camera.theta = a + 1.5f + 0.7f * std::sin(a * 3.f); // (turning left and right on the way)
    } else if (u < 0.78f) {
        const float v = (u - 0.58f) / 0.2f;
        camera.radius = 18.f;
        camera.phi = 1.32f;
        camera.theta = v * kTurn;
    } else {
        const float v = (u - 0.78f) / 0.22f;
        up = 10.f;
        camera.radius = 320.f;
        camera.phi = 0.85f;
        camera.theta = 0.6f + v * 1.2f;
    }
    if (const auto z = sample_terrain_editor_xy_opt(x, y)) speed_run.cz = *z;
    camera.target_x = x;
    camera.target_y = y;
    camera.target_z = speed_run.cz + up;
    camera.ground_z = speed_run.cz;
    camera.reset_mouse();
    st.weather_id = u > 0.25f && u < 0.5f ? 2 : 0;
    st.sim_hour = u < 0.45f ? 9.f + u / 0.45f * 9.f : u < 0.65f ? 22.f : 9.f + (u - 0.65f) / 0.35f * 7.f;
};

auto speed_test_end = [&](const char* why) { // stopped: nothing is left of it
    speed_test_restore();
    log::info(std::string("BENCH stopped: ") + why);
    panel.set_status(omsi::ui::i18n::tr_lit("Prueba de velocidad cancelada: todo quedó como estaba."));
};

auto speed_test_frame = [&]() {
    auto& t = ui::g_speed_test;
    using Phase = SpeedTestRun::Phase;
    static const char* const kNames[] = {"minimum", "very_low", "low", "medium", "high", "ultra"};
    if (speed_run.phase == Phase::Idle) {
        // (the Esc that stopped it is not one for the editor)
        if (t.block_keys && (glfwGetKey)(window, GLFW_KEY_ESCAPE) != GLFW_PRESS) t.block_keys = false;
        if (t.request) speed_test_start();
        return;
    }
    const double now = glfwGetTime();
    const double dt = now - speed_run.t_last;
    speed_run.t_last = now;
    if (t.cancel) return speed_test_end("cancelled");
    if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0) return speed_test_end("minimised");
    if (stream_busy()) speed_run.t_calm = now;

    const auto finish = [&]() {
        speed_test_restore();
        t.tries = speed_run.tries;
        t.measured = !t.tries.empty();
        t.best = ui::recommended_for_this_pc();
        t.good = false;
        const ui::SpeedTest::Try* pick = nullptr; // the highest that runs well, else the lowest tried
        for (const auto& r : t.tries)
            if (r.avg >= 60.f && r.low1 >= 30.f && (!pick || r.quality > pick->quality)) pick = &r;
        if (pick) t.good = true;
        else
            for (const auto& r : t.tries)
                if (!pick || r.quality < pick->quality) pick = &r;
        if (pick) t.best = pick->quality;
        char line[160];
        std::snprintf(line, sizeof(line), "BENCH_CHOICE %s avg=%.1f low1=%.1f good=%d secs=%.1f", kNames[t.best], pick ? pick->avg : 0.f,
                      pick ? pick->low1 : 0.f, t.good ? 1 : 0, now - speed_run.t_begin);
        log::info(line);
        t.finished = true;
    };
    if (now - speed_run.t_begin > kSpeedMost) return finish();

    const double in = now - speed_run.t_phase;
    const float share = 1.f / static_cast<float>(kSpeedTries), done = static_cast<float>(speed_run.tries.size());
    if (speed_run.phase == Phase::Settle) {
        // once round at double speed: the pictures of the rain and the night are loaded before they are measured
        speed_test_pose(static_cast<float>(std::fmod(in / (kSpeedMeasure * 0.5), 1.0)));
        const double most = speed_run.tries.empty() ? kSpeedWaitFirst : kSpeedWaitNext;
        const double least = speed_run.tries.empty() ? kSpeedMeasure * 0.5 : kSpeedDrop;
        t.progress = (std::max)(t.progress, (done + 0.3f * static_cast<float>((std::min)(1.0, in / most))) * share);
        if (in >= most || (in >= least && now - speed_run.t_calm > 0.4)) {
            speed_run.phase = Phase::Measure;
            speed_run.t_phase = now;
        }
        return;
    }
    if (in > 0.05 && dt > 0.0 && dt < 2.0) { // (the first frames belong to the change of place)
        const float ms = static_cast<float>(dt * 1000.0);
        speed_run.all.push_back(ms);
        if (!stream_busy()) speed_run.calm.push_back(ms);
        if (ms > 16.7f) ++speed_run.slow[frame_profiler.last_top];
        if (ms > speed_run.worst) {
            speed_run.worst = ms;
            speed_run.worst_by = frame_profiler.last_top;
        }
    }
    t.progress = (std::max)(t.progress, (done + 0.3f + 0.7f * static_cast<float>((std::min)(1.0, in / kSpeedMeasure))) * share);
    if (now - speed_run.t_shown > 0.25 && dt > 0.0) {
        speed_run.t_shown = now;
        double sum = 0.0;
        const std::size_t n = (std::min)(speed_run.all.size(), std::size_t{60});
        for (std::size_t i = speed_run.all.size() - n; i < speed_run.all.size(); ++i) sum += speed_run.all[i];
        if (sum > 0.0) t.fps = static_cast<float>(1000.0 * static_cast<double>(n) / sum);
    }
    if (in < kSpeedMeasure) {
        speed_test_pose(static_cast<float>(in / kSpeedMeasure));
        return;
    }
    // this preset is measured (without the frames in which tiles were loading, if enough are left)
    double calm_ms = 0.0;
    for (const float x : speed_run.calm) calm_ms += x;
    auto& v = calm_ms > kSpeedMeasure * 500.0 ? speed_run.calm : speed_run.all;
    if (v.empty()) return finish();
    const SpeedFigures f = speed_test_figures(v);
    ui::SpeedTest::Try r;
    r.quality = t.quality;
    r.avg = f.avg;
    r.low1 = f.low1;
    char line[320];
    std::snprintf(line, sizeof(line), "BENCH_PRESET %s avg=%.1f low1=%.1f low01=%.1f min=%.1f over6.9=%d over16.7=%d frames=%zu loading=%zu",
                  kNames[r.quality], f.avg, f.low1, f.low01, f.lowest, f.over_6_9, f.over_16_7, v.size(), speed_run.all.size() - speed_run.calm.size());
    log::info(line);
    {
        // the same to be read by a person, over every frame of the flight (also those in which something loaded)
        const SpeedFigures a = speed_test_figures(speed_run.all);
        std::snprintf(line, sizeof(line),
                      "PRUEBA DE VELOCIDAD %s: media %.0f fps | 1%% %.0f | 0,1%% %.0f | minimo %.0f | %zu cuadros: %d de mas de 6,9 ms y %d de mas de "
                      "16,7 ms | el peor %.1f ms (%s)",
                      kNames[r.quality], a.avg, a.low1, a.low01, a.lowest, speed_run.all.size(), a.over_6_9, a.over_16_7, speed_run.worst,
                      speed_run.worst_by.c_str());
        log::info(line);
        std::string by;
        for (const auto& [what, n] : speed_run.slow) by += " " + what + "=" + std::to_string(n);
        if (!by.empty()) log::info("PRUEBA DE VELOCIDAD, cuadros de mas de 16,7 ms por causa:" + by);
    }
    // quick enough but for a few long frames: they may be files read for the first time, so it is flown once more
    if (r.avg >= 60.f && r.low1 < 30.f && speed_run.again != r.quality) {
        speed_run.again = r.quality;
        speed_run.all.clear();
        speed_run.calm.clear();
        speed_run.slow.clear();
        speed_run.worst = 0.f;
        speed_run.t_phase = now;
        return;
    }
    speed_run.tries.push_back(r);
    const auto tried = [&](const int q) {
        return std::any_of(speed_run.tries.begin(), speed_run.tries.end(), [&](const auto& x) { return x.quality == q; });
    };
    const int next = r.quality + (r.avg >= 60.f && r.low1 >= 30.f ? 1 : -1);
    if (static_cast<int>(speed_run.tries.size()) >= kSpeedTries || next < 0 || next >= omsi::kQualityPresetCount || tried(next)) return finish();
    speed_test_try(next);
};
