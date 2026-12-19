// Vista > Street View: the panorama nearest to the camera as a translucent background over the 3D view (under the
// panels), with the camera's eye held on the panorama's spot: you look around freely, and moving (WASD / drag)
// hops to the next panorama in that direction. Plus "Abrir en Google Maps" at the camera's spot and heading.
struct StreetViewState {
    app::streetview::Loader loader;
    app::streetview::Pano pano;
    bool has_pano = false;
    bool lock_camera = true;
    float opacity = 0.5f;
    float eye_h = 2.5f; // Google's camera height over the ground
    std::uint64_t srv_cpu = 0, srv_gpu = 0;
    std::filesystem::path bound;
    bool srv_ok = false;
    float px = 0.f, py = 0.f, pz = 0.f; // panorama spot in editor world coordinates
    float push_x = 0.f, push_y = 0.f;   // movement the user asked for since the last hop
    bool want_first = true;
    bool leveled = false;
    std::string err;
    // coverage (Google's blue lines) over the ground
    app::streetview::CoverageLoader cov_loader;
    app::streetview::Coverage cov;
    bool has_cov = false, show_cov = true, cov_srv_ok = false;
    std::uint64_t cov_srv_cpu = 0, cov_srv_gpu = 0;
    std::filesystem::path cov_bound;
    std::vector<std::array<float, 3>> cov_pts; // grid vertices on the ground (world)
    float cov_opacity = 0.9f;
};
static StreetViewState s_sv;

// editor world (x east, y north) <-> WGS84 by the active tile's bounds (linear: fine over a few km)
auto sv_geo = [&](float wx, float wy, double& lat, double& lon) -> bool {
    const auto active = centerkachel_as_active();
    const auto& layout = world.tile_layout();
    const auto b = map::tile_wgs84_bounds(cfg.global, layout, active.grid_x, active.grid_y, geo_settings.ref_lat,
                                          geo_settings.ref_lon);
    if (!b) return false;
    float size = 300.f;
    if (const auto* m = layout.find_grid(active.grid_x, active.grid_y)) size = m->size_meters;
    const auto o = map::tile_origin_xy(layout, active.grid_x, active.grid_y);
    lat = b->south + (static_cast<double>(wy - o.second) / size) * (b->north - b->south);
    lon = b->west + (static_cast<double>(wx - o.first) / size) * (b->east - b->west);
    return true;
};
auto sv_world = [&](double lat, double lon, float& wx, float& wy) -> bool {
    const auto active = centerkachel_as_active();
    const auto& layout = world.tile_layout();
    const auto b = map::tile_wgs84_bounds(cfg.global, layout, active.grid_x, active.grid_y, geo_settings.ref_lat,
                                          geo_settings.ref_lon);
    if (!b || b->north == b->south || b->east == b->west) return false;
    float size = 300.f;
    if (const auto* m = layout.find_grid(active.grid_x, active.grid_y)) size = m->size_meters;
    const auto o = map::tile_origin_xy(layout, active.grid_x, active.grid_y);
    wx = o.first + static_cast<float>((lon - b->west) / (b->east - b->west) * size);
    wy = o.second + static_cast<float>((lat - b->south) / (b->north - b->south) * size);
    return true;
};

auto draw_streetview = [&]() {
    auto& st = panel.imgui_state();
    static bool s_env_open = std::getenv("OMSI_STREETVIEW") != nullptr; // (test: open on start)
    if (s_env_open) {
        s_env_open = false;
        st.streetview_open = true;
    }
    if (!st.streetview_open) {
        s_sv.want_first = true;
        s_sv.leveled = false;
        return;
    }
    float ex = 0.f, ey = 0.f, ez = 0.f;
    camera.eye_position(ex, ey, ez);
    const float fdx = camera.target_x - ex, fdy = camera.target_y - ey, fdz = camera.target_z - ez;
    const float flen = (std::max)(1.e-4f, std::sqrt(fdx * fdx + fdy * fdy + fdz * fdz));
    const double heading = std::fmod(std::atan2(fdx, fdy) * 57.29577951 + 360.0, 360.0);
    const double pitch = std::asin((std::clamp)(fdz / flen, -1.f, 1.f)) * 57.29577951;

    // new panorama in
    {
        app::streetview::Pano np;
        if (s_sv.loader.take(np)) {
            float wx = 0.f, wy = 0.f;
            if (sv_world(np.lat, np.lon, wx, wy)) {
                s_sv.pano = np;
                s_sv.has_pano = true;
                s_sv.px = wx;
                s_sv.py = wy;
                float gz = ez - s_sv.eye_h;
                if (camera.sample_ground_xy)
                    if (const auto g = camera.sample_ground_xy(wx, wy)) gz = *g;
                s_sv.pz = gz + s_sv.eye_h;
                s_sv.push_x = s_sv.push_y = 0.f;
                // first panorama: the view level, at eye height, as Street View opens (the editor's camera
                // looked down at 45 degrees and only the pavement under the car showed)
                if (s_sv.lock_camera && !s_sv.leveled) {
                    s_sv.leveled = true;
                    if (!camera.fly_mode) {
                        camera.phi = 0.5f * 3.14159265f;
                        camera.radius = (std::max)(camera.min_radius, 5.f);
                    }
                }
            }
        }
    }
    if (s_sv.want_first && !s_sv.loader.busy()) {
        s_sv.want_first = false;
        double lat = 0.0, lon = 0.0;
        if (sv_geo(ex, ey, lat, lon)) s_sv.loader.request(lat, lon, 50);
        else s_sv.err = "el mapa no tiene coordenadas reales (Tile > geo: lat/lon de referencia)";
    }

    // the eye stays on the panorama's spot; a push of a few metres hops to the next one that way
    if (s_sv.has_pano && s_sv.lock_camera) {
        const float mx = ex - s_sv.px, my = ey - s_sv.py;
        s_sv.push_x += mx;
        s_sv.push_y += my;
        camera.target_x -= ex - s_sv.px;
        camera.target_y -= ey - s_sv.py;
        camera.target_z -= ez - s_sv.pz;
        const float pl = std::sqrt(s_sv.push_x * s_sv.push_x + s_sv.push_y * s_sv.push_y);
        if (pl > 1.5f && !s_sv.loader.busy()) {
            const float nx = s_sv.px + s_sv.push_x / pl * 10.f, ny = s_sv.py + s_sv.push_y / pl * 10.f;
            double lat = 0.0, lon = 0.0;
            if (sv_geo(nx, ny, lat, lon)) s_sv.loader.request(lat, lon, 12);
            s_sv.push_x = s_sv.push_y = 0.f;
        }
    }

    // texture of the panorama for ImGui
    if (s_sv.has_pano && s_sv.bound != s_sv.pano.image) {
        if (!s_sv.srv_cpu) {
            D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
            D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
            if (imgui_overlay.alloc_srv(&cpu, &gpu)) {
                s_sv.srv_cpu = static_cast<std::uint64_t>(cpu.ptr);
                s_sv.srv_gpu = static_cast<std::uint64_t>(gpu.ptr);
            }
        }
        if (s_sv.srv_cpu && renderer.copy_file_texture_srv(s_sv.pano.image, s_sv.srv_cpu)) {
            s_sv.bound = s_sv.pano.image;
            s_sv.srv_ok = true;
        }
    }

    // the sphere: a grid in the panorama's (u, v), each vertex a direction from the eye, projected like the 3D
    if (s_sv.srv_ok && s_sv.opacity > 0.01f) {
        float mx_ = 0.f, my_ = 0.f, fw = 1.f, fh = 1.f;
        input::cursor_to_framebuffer(window, mx_, my_, fw, fh);
        const float asp = (fh > 0.f) ? fw / fh : 16.f / 9.f;
        float wvp[16]{};
        camera.build_world_view_proj(asp, wvp);
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float kx = disp.x / (std::max)(1.f, fw), ky = disp.y / (std::max)(1.f, fh);
        float cx = 0.f, cy = 0.f, cz = 0.f;
        camera.eye_position(cx, cy, cz);
        const auto& pn = s_sv.pano;
        const float umax = pn.image_w > 0 ? static_cast<float>(pn.width) / pn.image_w : 1.f;
        const float vmax = pn.image_h > 0 ? static_cast<float>(pn.height) / pn.image_h : 1.f;
        constexpr int kU = 64, kV = 32;
        constexpr float R = 40.f;
        std::vector<ImVec2> sp((kU + 1) * (kV + 1));
        std::vector<std::uint8_t> ok((kU + 1) * (kV + 1));
        for (int j = 0; j <= kV; ++j)
            for (int i = 0; i <= kU; ++i) {
                const float u = static_cast<float>(i) / kU, v = static_cast<float>(j) / kV;
                const float hd = static_cast<float>((pn.heading_deg + (u - 0.5) * 360.0) * 0.0174532925);
                const float pt = (0.5f - v) * 3.14159265f;
                const float dx = std::sin(hd) * std::cos(pt), dy = std::cos(hd) * std::cos(pt), dz = std::sin(pt);
                float sx = 0.f, sy = 0.f;
                const bool vis = world_to_screen(cx + dx * R, cy + dy * R, cz + dz * R, 0.f, 0.f, fw, fh, wvp, sx, sy);
                sp[j * (kU + 1) + i] = ImVec2(sx * kx, sy * ky);
                ok[j * (kU + 1) + i] = vis ? 1 : 0;
            }
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const ImU32 col = IM_COL32(255, 255, 255, static_cast<int>(s_sv.opacity * 255.f));
        dl->PushTextureID(static_cast<ImTextureID>(s_sv.srv_gpu));
        for (int j = 0; j < kV; ++j)
            for (int i = 0; i < kU; ++i) {
                const int a = j * (kU + 1) + i, b = a + 1, c = a + kU + 2, d = a + kU + 1;
                if (!ok[a] || !ok[b] || !ok[c] || !ok[d]) continue;
                const float u0 = umax * i / kU, u1 = umax * (i + 1) / kU;
                const float v0 = vmax * j / kV, v1 = vmax * (j + 1) / kV;
                dl->PrimReserve(6, 4);
                dl->PrimQuadUV(sp[a], sp[b], sp[c], sp[d], ImVec2(u0, v0), ImVec2(u1, v0), ImVec2(u1, v1), ImVec2(u0, v1),
                               col);
            }
        dl->PopTextureID();
    }

    // coverage: the 3x3 block around the camera, again when the camera leaves its centre tile
    constexpr int kCovG = 24; // grid cells per side
    if (s_sv.show_cov) {
        double lat = 0.0, lon = 0.0;
        if (sv_geo(ex, ey, lat, lon)) {
            double tx = 0, ty = 0;
            app::streetview::tile_from_latlon(lat, lon, s_sv.cov.z, tx, ty);
            const bool inside = s_sv.has_cov && static_cast<int>(std::floor(tx)) == s_sv.cov.x0 + 1 &&
                                static_cast<int>(std::floor(ty)) == s_sv.cov.y0 + 1;
            if (!inside && !s_sv.cov_loader.busy()) s_sv.cov_loader.request(lat, lon);
        }
        app::streetview::Coverage nc;
        if (s_sv.cov_loader.take(nc)) {
            s_sv.cov = nc;
            s_sv.has_cov = true;
            s_sv.cov_pts.assign((kCovG + 1) * (kCovG + 1), {0.f, 0.f, 0.f});
            for (int j = 0; j <= kCovG; ++j)
                for (int i = 0; i <= kCovG; ++i) {
                    double la = 0, lo = 0;
                    app::streetview::latlon_from_tile(nc.x0 + nc.n * static_cast<double>(i) / kCovG,
                                                      nc.y0 + nc.n * static_cast<double>(j) / kCovG, nc.z, la, lo);
                    float wx = 0.f, wy = 0.f;
                    sv_world(la, lo, wx, wy);
                    float gz = ez - 2.f;
                    if (camera.sample_ground_xy)
                        if (const auto g = camera.sample_ground_xy(wx, wy)) gz = *g;
                    s_sv.cov_pts[j * (kCovG + 1) + i] = {wx, wy, gz + 0.3f};
                }
        }
        if (s_sv.has_cov && s_sv.cov_bound != s_sv.cov.image) {
            if (!s_sv.cov_srv_cpu) {
                D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
                D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
                if (imgui_overlay.alloc_srv(&cpu, &gpu)) {
                    s_sv.cov_srv_cpu = static_cast<std::uint64_t>(cpu.ptr);
                    s_sv.cov_srv_gpu = static_cast<std::uint64_t>(gpu.ptr);
                }
            }
            if (s_sv.cov_srv_cpu && renderer.copy_file_texture_srv(s_sv.cov.image, s_sv.cov_srv_cpu)) {
                s_sv.cov_bound = s_sv.cov.image;
                s_sv.cov_srv_ok = true;
            }
        }
        if (s_sv.cov_srv_ok && s_sv.cov_pts.size() == static_cast<std::size_t>((kCovG + 1) * (kCovG + 1))) {
            float mx_ = 0.f, my_ = 0.f, fw = 1.f, fh = 1.f;
            input::cursor_to_framebuffer(window, mx_, my_, fw, fh);
            const float asp = (fh > 0.f) ? fw / fh : 16.f / 9.f;
            float wvp[16]{};
            camera.build_world_view_proj(asp, wvp);
            const ImVec2 disp = ImGui::GetIO().DisplaySize;
            const float kx = disp.x / (std::max)(1.f, fw), ky = disp.y / (std::max)(1.f, fh);
            std::vector<ImVec2> sp(s_sv.cov_pts.size());
            std::vector<std::uint8_t> ok(s_sv.cov_pts.size());
            for (std::size_t k = 0; k < s_sv.cov_pts.size(); ++k) {
                float sx = 0.f, sy = 0.f;
                const auto& q = s_sv.cov_pts[k];
                ok[k] = world_to_screen(q[0], q[1], q[2], 0.f, 0.f, fw, fh, wvp, sx, sy) ? 1 : 0;
                sp[k] = ImVec2(sx * kx, sy * ky);
            }
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            const ImU32 col = IM_COL32(255, 255, 255, static_cast<int>(s_sv.cov_opacity * 255.f));
            dl->PushTextureID(static_cast<ImTextureID>(s_sv.cov_srv_gpu));
            for (int j = 0; j < kCovG; ++j)
                for (int i = 0; i < kCovG; ++i) {
                    const int a = j * (kCovG + 1) + i, b = a + 1, c = a + kCovG + 2, d = a + kCovG + 1;
                    if (!ok[a] || !ok[b] || !ok[c] || !ok[d]) continue;
                    const float u0 = static_cast<float>(i) / kCovG, u1 = static_cast<float>(i + 1) / kCovG;
                    const float v0 = static_cast<float>(j) / kCovG, v1 = static_cast<float>(j + 1) / kCovG;
                    dl->PrimReserve(6, 4);
                    dl->PrimQuadUV(sp[a], sp[b], sp[c], sp[d], ImVec2(u0, v0), ImVec2(u1, v0), ImVec2(u1, v1),
                                   ImVec2(u0, v1), col);
                }
            dl->PopTextureID();
        }
    }

    ImGui::SetNextWindowSize(ImVec2(300.f, 0.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f - 150.f, 80.f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(omsi::ui::i18n::tr_lit("Street View"), &st.streetview_open)) {
        ImGui::SliderFloat(omsi::ui::i18n::tr_lit("Opacidad"), &s_sv.opacity, 0.f, 1.f, "%.2f");
        ImGui::Checkbox(omsi::ui::i18n::tr_lit("Camara en la panoramica"), &s_sv.lock_camera);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s",omsi::ui::i18n::tr_lit("Mirar: libre. Moverse (WASD / arrastrar): salta a la panoramica "
                                                 "siguiente en esa direccion."));
        ImGui::Checkbox(omsi::ui::i18n::tr_lit("Lineas azules (donde hay Street View)"), &s_sv.show_cov);
        ImGui::SliderFloat(omsi::ui::i18n::tr_lit("Opacidad lineas"), &s_sv.cov_opacity, 0.f, 1.f, "%.2f");
        ImGui::SliderFloat(omsi::ui::i18n::tr_lit("Altura del ojo"), &s_sv.eye_h, 1.f, 4.f, "%.1f m");
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Buscar aca"))) {
            double lat = 0.0, lon = 0.0;
            if (sv_geo(ex, ey, lat, lon)) s_sv.loader.request(lat, lon, 50);
        }
        ImGui::SameLine();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Abrir en Google Maps"))) {
            double lat = 0.0, lon = 0.0;
            if (sv_geo(ex, ey, lat, lon)) app::streetview::open_in_browser(lat, lon, heading, pitch);
        }
        const std::string s = s_sv.loader.busy() || s_sv.err.empty() ? s_sv.loader.status() : s_sv.err;
        if (!s.empty()) ImGui::TextDisabled("%s", s.c_str());
    }
    ImGui::End();
};
