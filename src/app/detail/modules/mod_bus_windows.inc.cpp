    // The windows of the player's bus in the weather (included by mod_omsi_bus.inc.cpp): how fast they go through the
    // air, and the mist the cabin's damp leaves on their inner side - openOMSI's cabin air (oo_cabin_air). The picture is
    // drawn on the bus's own [matl_alphascale] Rain_Window_* panes (gfx/dx12/o3d/rain_glass_hlsl.inc).
    auto bus_windows = [&](OmsiBusInst& b, float dt) {
        if (!b.oo || &b != omsi_bus.get()) return;
        static float s_out[4] = {0.f, 0.f, 0.f, 0.f};
        static float s_acc = 1.f;
        static const OoBus* s_of = nullptr;
        s_acc += dt;
        if (s_acc > 0.25f || s_of != b.oo) { // (minutes pass before a pane mists over: four times a second is plenty)
            (void)oo_cabin_air(b.oo, s_of == b.oo ? s_acc : 0.f, bus_riders_aboard, s_out);
            s_acc = 0.f;
            s_of = b.oo;
            // (diagnostics: FEDITOR_MIST=<windscreen>,<sides>,<rear>,<defroster>)
            static const char* const s_fixed = std::getenv("FEDITOR_MIST");
            if (s_fixed) (void)std::sscanf(s_fixed, "%f,%f,%f,%f", &s_out[0], &s_out[1], &s_out[2], &s_out[3]);
        }
        OoStatus st{};
        (void)oo_status(b.oo, &st);
        gfx::dx12::HelloO3dRenderer::WindowWeather w;
        w.heading_rad = b.heading_deg * 3.14159265f / 180.f;
        const float v = st.speed_kmh / 3.6f;
        w.vel[0] = std::sin(w.heading_rad) * v - bus_air_wind[0] * 0.5f; // (the street's houses keep half the wind off)
        w.vel[1] = std::cos(w.heading_rad) * v - bus_air_wind[1] * 0.5f;
        for (int k = 0; k < 3; ++k) w.mist[k] = s_out[k];
        w.defrost = s_out[3];
        w.eye_inside = bus_drive_active && (bus_cam_mode == 1 || bus_cam_mode == 3);
        renderer.set_window_weather(w);
    };
