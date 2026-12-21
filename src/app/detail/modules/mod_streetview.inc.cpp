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
    bool set_fly = false;
    bool placed_valid = false; // the eye was put on the panorama last frame (its drift since then = user movement)
    bool drag = false, drag_moved = false; // left drag on the view = look around (Google's grab-the-photo)
    float drag_x = 0.f, drag_y = 0.f, drag_sum = 0.f;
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

// the manual alignment of Street View / Google 3D is the map's: kept with its geo settings (and the panel's copy, so
// a later save from the Tile tab does not put the old values back)
auto geo_offsets_save = [&]() {
    auto& tg = panel.imgui_state().tile_geo;
    tg.g3_off_e = geo_settings.g3_off_e;
    tg.g3_off_n = geo_settings.g3_off_n;
    tg.g3_off_z = geo_settings.g3_off_z;
    tg.g3_rot_deg = geo_settings.g3_rot_deg;
    tg.sv_off_e = geo_settings.sv_off_e;
    tg.sv_off_n = geo_settings.sv_off_n;
    tg.sv_rot_deg = geo_settings.sv_rot_deg;
    map::save_editor_geo_settings(cfg.global.root, geo_settings);
};

auto draw_streetview = [&]() {
    sv_owns_lmb = false;
    auto& st = panel.imgui_state();
    static bool s_env_open = std::getenv("OMSI_STREETVIEW") != nullptr; // (test: open on start)
    if (s_env_open) {
        s_env_open = false;
        st.streetview_open = true;
    }
    if (!st.streetview_open) {
        s_sv.want_first = true;
        s_sv.leveled = false;
        if (!s_sv.bound.empty()) { // (its 128 MB out of VRAM)
            renderer.release_file_texture(s_sv.bound);
            s_sv.bound.clear();
            s_sv.srv_ok = false;
        }
        if (s_sv.set_fly) { // (back to the editor's own camera)
            s_sv.set_fly = false;
            camera.fly_mode = false;
        }
        return;
    }
    float ex = 0.f, ey = 0.f, ez = 0.f;
    camera.eye_position(ex, ey, ez);
    sv_owns_lmb = s_sv.lock_camera; // (the left button looks around, it does not pick objects)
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
                wx += geo_settings.sv_off_e;
                wy += geo_settings.sv_off_n;
                s_sv.pano = np;
                s_sv.has_pano = true;
                s_sv.px = wx;
                s_sv.py = wy;
                float gz = ez - s_sv.eye_h;
                if (camera.sample_ground_xy)
                    if (const auto g = camera.sample_ground_xy(wx, wy)) gz = *g;
                s_sv.pz = gz + s_sv.eye_h;
                s_sv.push_x = s_sv.push_y = 0.f;
                s_sv.placed_valid = false; // (the snap onto the new spot is not the user moving)
                // first panorama: the view level, at eye height, as Street View opens (the editor's camera
                // looked down at 45 degrees and only the pavement under the car showed)
                // The free-fly camera keeps the eye where it is put; the orbit camera eases its own target back
                // every frame, so the eye never stayed on the panorama (16 m off, and that drift read as "moving"
                // and hopped panoramas by itself).
                if (s_sv.lock_camera && !s_sv.leveled) {
                    s_sv.leveled = true;
                    if (!camera.fly_mode) {
                        camera.phi = 0.5f * 3.14159265f;
                        camera.radius = (std::max)(camera.min_radius, 5.f);
                        camera.fly_mode = true;
                        camera.sync_fly_from_orbit();
                        s_sv.set_fly = true;
                        // (test: looking along the first link, slightly down, so its arrow is in the capture)
                        if (std::getenv("OMSI_SV_TEST") && !np.links.empty()) {
                            const double h = np.links[0].bearing_deg * 0.0174532925;
                            camera.set_fly_look(static_cast<float>(std::atan2(std::cos(h), std::sin(h))), -0.15f);
                            log::info("svtest look link0=" + std::to_string(np.links[0].bearing_deg) +
                                      " fly=" + std::to_string(camera.fly_mode));
                        }
                    }
                }
            }
        }
    }
    if (s_sv.want_first && !s_sv.loader.busy()) {
        s_sv.want_first = false;
        double lat = 0.0, lon = 0.0;
        if (sv_geo(ex - geo_settings.sv_off_e, ey - geo_settings.sv_off_n, lat, lon)) s_sv.loader.request(lat, lon, 50);
        else s_sv.err = "el mapa no tiene coordenadas reales (Tile > geo: lat/lon de referencia)";
    }

    // the eye stays on the panorama's spot; a push of a few metres hops to the next one that way
    if (s_sv.has_pano && s_sv.lock_camera) {
        camera.eye_position(ex, ey, ez); // (fresh: leveling / free-fly above may have moved it this frame)
        // only what the user moved since we put the eye there last frame
        if (s_sv.placed_valid) {
            s_sv.push_x += ex - s_sv.px;
            s_sv.push_y += ey - s_sv.py;
        }
        s_sv.placed_valid = true;
        camera.target_x -= ex - s_sv.px;
        camera.target_y -= ey - s_sv.py;
        camera.target_z -= ez - s_sv.pz;
        const float pl = std::sqrt(s_sv.push_x * s_sv.push_x + s_sv.push_y * s_sv.push_y);
        if (pl > 1.5f && !s_sv.loader.busy()) {
            const float nx = s_sv.px + s_sv.push_x / pl * 10.f, ny = s_sv.py + s_sv.push_y / pl * 10.f;
            double lat = 0.0, lon = 0.0;
            if (sv_geo(nx - geo_settings.sv_off_e, ny - geo_settings.sv_off_n, lat, lon)) s_sv.loader.request(lat, lon, 12);
            log::info("streetview hop push=(" + std::to_string(s_sv.push_x) + "," + std::to_string(s_sv.push_y) + ")");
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
        // (full size even with "texturas max 256": at 256 px the photo was a blur)
        gfx::dx12::set_thread_ignore_texture_max_edge(true);
        const bool bound_ok = s_sv.srv_cpu && renderer.copy_file_texture_srv(s_sv.pano.image, s_sv.srv_cpu);
        gfx::dx12::set_thread_ignore_texture_max_edge(false);
        if (bound_ok) {
            // the previous panorama out of VRAM (128 MB each at 8192 x 4096)
            if (!s_sv.bound.empty()) renderer.release_file_texture(s_sv.bound);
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
                const float hd = static_cast<float>((pn.heading_deg + geo_settings.sv_rot_deg + (u - 0.5) * 360.0) * 0.0174532925);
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
        static double s_diag_t = 0.0;
        if (std::getenv("OMSI_SV_TEST") && glfwGetTime() - s_diag_t > 2.0) {
            s_diag_t = glfwGetTime();
            int nv = 0;
            for (auto o : ok) nv += o;
            log::info("svdiag verts_ok=" + std::to_string(nv) + "/" + std::to_string(ok.size()) + " sp0=(" +
                      std::to_string(sp[(kV / 2) * (kU + 1) + kU / 2].x) + "," +
                      std::to_string(sp[(kV / 2) * (kU + 1) + kU / 2].y) + ") eye=(" + std::to_string(cx) + "," +
                      std::to_string(cy) + "," + std::to_string(cz) + ") pano=(" + std::to_string(s_sv.px) + "," +
                      std::to_string(s_sv.py) + ") links=" + std::to_string(pn.links.size()) + " op=" +
                      std::to_string(s_sv.opacity) + " img=" + pn.image.filename().string() + " " +
                      std::to_string(pn.image_w) + "x" + std::to_string(pn.image_h) + " vtx=" +
                      std::to_string(dl->VtxBuffer.Size) + " heading=" + std::to_string(heading) +
                      (pn.links.empty() ? std::string() : " link0=" + std::to_string(pn.links[0].bearing_deg)));
        }
    }

    // look around like Google Street View: hold the left button on the view and drag the photo (drag right turns the
    // view left, drag down looks up); a click without a drag still takes an arrow
    if (s_sv.lock_camera && camera.fly_mode) {
        const ImGuiIO& io = ImGui::GetIO();
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.WantCaptureMouse) {
            s_sv.drag = true;
            s_sv.drag_moved = false;
            s_sv.drag_sum = 0.f;
            s_sv.drag_x = io.MousePos.x;
            s_sv.drag_y = io.MousePos.y;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) s_sv.drag = false;
        if (s_sv.drag) {
            const float mdx = io.MousePos.x - s_sv.drag_x, mdy = io.MousePos.y - s_sv.drag_y;
            s_sv.drag_x = io.MousePos.x;
            s_sv.drag_y = io.MousePos.y;
            s_sv.drag_sum += std::fabs(mdx) + std::fabs(mdy);
            if (s_sv.drag_sum > 4.f) s_sv.drag_moved = true;
            if (mdx != 0.f || mdy != 0.f) {
                // one pixel = one pixel of the photo: the field of view over the window height
                const float k = camera.fov_y_rad / (std::max)(1.f, io.DisplaySize.y);
                float cx0 = 0.f, cy0 = 0.f, cz0 = 0.f;
                camera.eye_position(cx0, cy0, cz0);
                const float gx = camera.target_x - cx0, gy = camera.target_y - cy0, gz = camera.target_z - cz0;
                const float gl = (std::max)(1.e-4f, std::sqrt(gx * gx + gy * gy + gz * gz));
                const float yaw = std::atan2(gy, gx), pt = std::asin((std::clamp)(gz / gl, -1.f, 1.f));
                camera.set_fly_look(yaw + mdx * k, (std::clamp)(pt + mdy * k, -1.45f, 1.45f));
            }
        }
    }

    // arrows to the neighbouring panoramas, on the ground ahead of the eye like Google's: click one, or Up goes to
    // the one most in front
    if (s_sv.has_pano && !s_sv.pano.links.empty()) {
        float mx_ = 0.f, my_ = 0.f, fw = 1.f, fh = 1.f;
        input::cursor_to_framebuffer(window, mx_, my_, fw, fh);
        const float asp = (fh > 0.f) ? fw / fh : 16.f / 9.f;
        float wvp[16]{};
        camera.build_world_view_proj(asp, wvp);
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float kx = disp.x / (std::max)(1.f, fw), ky = disp.y / (std::max)(1.f, fh);
        const float gz = s_sv.pz - s_sv.eye_h + 0.15f;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const bool click = ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !s_sv.drag_moved && !ImGui::GetIO().WantCaptureMouse;
        int go = -1, best_front = -1;
        double best_dd = 60.0;
        for (std::size_t li = 0; li < s_sv.pano.links.size(); ++li) {
            const auto& L = s_sv.pano.links[li];
            const float b = static_cast<float>((L.bearing_deg + geo_settings.sv_rot_deg) * 0.0174532925);
            const float fx = std::sin(b), fy = std::cos(b); // forward on the ground
            const float rx = fy, ry = -fx;                  // right
            auto P = [&](float fwd, float side, ImVec2& out) {
                float sx = 0.f, sy = 0.f;
                const bool v = world_to_screen(s_sv.px + fx * fwd + rx * side, s_sv.py + fy * fwd + ry * side, gz, 0.f,
                                               0.f, fw, fh, wvp, sx, sy);
                out = ImVec2(sx * kx, sy * ky);
                return v;
            };
            ImVec2 tip, l1, l2, n1, n2;
            // (8 m ahead: at 4 m they fell below the bottom of a level view)
            if (!P(9.4f, 0.f, tip) || !P(7.4f, -1.3f, l1) || !P(7.4f, 1.3f, l2) || !P(8.1f, -0.5f, n1) ||
                !P(8.1f, 0.5f, n2))
                continue;
            // chevron: two triangles (tip-l1-n1, tip-n2-l2)
            const bool hov = ImTriangleContainsPoint(tip, l1, n1, mouse) || ImTriangleContainsPoint(tip, n2, l2, mouse) ||
                             ImTriangleContainsPoint(n1, l1, l2, mouse) || ImTriangleContainsPoint(n1, l2, n2, mouse);
            const ImU32 fill = hov ? IM_COL32(255, 214, 80, 235) : IM_COL32(255, 255, 255, 215);
            dl->AddTriangleFilled(tip, l1, n1, fill);
            dl->AddTriangleFilled(tip, n2, l2, fill);
            const ImVec2 outline[5] = {tip, l1, n1, n2, l2};
            const ImVec2 poly[6] = {tip, l1, n1, n2, l2, tip};
            (void)outline;
            dl->AddPolyline(poly, 6, IM_COL32(20, 20, 20, 200), ImDrawFlags_None, 2.f);
            if (hov && click) go = static_cast<int>(li);
            double dd = std::fabs(std::fmod(L.bearing_deg + geo_settings.sv_rot_deg + 720.0, 360.0) - heading);
            if (dd > 180.0) dd = 360.0 - dd;
            if (dd < best_dd) {
                best_dd = dd;
                best_front = static_cast<int>(li);
            }
        }
        if (go < 0 && best_front >= 0 && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_UpArrow, false))
            go = best_front;
        if (go >= 0 && !s_sv.loader.busy()) {
            const auto& L = s_sv.pano.links[static_cast<std::size_t>(go)];
            s_sv.loader.request(L.lat, L.lon, 5);
            log::info("streetview arrow go=" + std::to_string(go));
        }
    }

    // test (OMSI_SV_TEST): no UI, the panorama at 100% and 0% in turns of 8 s, to compare it with the 3D
    static const bool s_sv_test = std::getenv("OMSI_SV_TEST") != nullptr;
    if (s_sv_test && s_sv.srv_ok) {
        const float want = (std::fmod(glfwGetTime(), 16.0) < 8.0) ? 1.f : 0.f;
        if (want != s_sv.opacity) log::info(want > 0.5f ? "svtest phase pano" : "svtest phase 3d");
        s_sv.opacity = want;
    }

    // coverage: the 3x3 block around the camera, again when the camera leaves its centre tile
    constexpr int kCovG = 24; // grid cells per side
    if (s_sv.show_cov) {
        double lat = 0.0, lon = 0.0;
        if (sv_geo(ex - geo_settings.sv_off_e, ey - geo_settings.sv_off_n, lat, lon)) {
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
                    wx += geo_settings.sv_off_e;
                    wy += geo_settings.sv_off_n;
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

    // Left / Right held: turn smoothly (90 degrees a second), as Google's arrow keys
    if (camera.fly_mode && !ImGui::GetIO().WantTextInput) {
        const float dir = (ImGui::IsKeyDown(ImGuiKey_RightArrow) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_LeftArrow) ? 1.f : 0.f);
        if (dir != 0.f) {
            const float yaw = std::atan2(fdy, fdx), pt = static_cast<float>(pitch * 0.0174532925);
            camera.set_fly_look(yaw - dir * 1.5708f * ImGui::GetIO().DeltaTime, pt);
        }
    }

    // the way out, always in sight: a bar on top of the 3D view, and Esc
    if (!s_sv_test) {
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos(ImVec2(disp.x * 0.5f, 118.f), ImGuiCond_Always, ImVec2(0.5f, 0.f));
        ImGui::SetNextWindowBgAlpha(0.82f);
        const ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                    ImGuiWindowFlags_NoNav;
        if (ImGui::Begin("##sv_exit_bar", nullptr, fl)) {
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(200, 60, 50, 255));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(230, 80, 66, 255));
            const bool out = ImGui::Button(omsi::ui::i18n::tr_lit("X  Salir de Street View (Esc)"));
            ImGui::PopStyleColor(2);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130.f);
            ImGui::SliderFloat("##sv_op", &s_sv.opacity, 0.f, 1.f, "Foto %.2f");
            ImGui::SameLine();
            ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Arrastrar: mirar  |  clic en flecha / Arriba: avanzar  |  <- ->: girar"));
            if (out) st.streetview_open = false;
        }
        ImGui::End();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup))
            st.streetview_open = false;
    }

    if (s_sv_test) return;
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
        ImGui::SeparatorText(omsi::ui::i18n::tr_lit("Corregir posicion (se guarda en el mapa)"));
        bool svd = false, svm = false;
        svm |= ImGui::DragFloat(omsi::ui::i18n::tr_lit("Este##sve"), &geo_settings.sv_off_e, 0.02f, -80.f, 80.f, "%.2f m");
        svd |= ImGui::IsItemDeactivatedAfterEdit();
        svm |= ImGui::DragFloat(omsi::ui::i18n::tr_lit("Norte##svn"), &geo_settings.sv_off_n, 0.02f, -80.f, 80.f, "%.2f m");
        svd |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::DragFloat(omsi::ui::i18n::tr_lit("Giro de la foto##svr"), &geo_settings.sv_rot_deg, 0.05f, -180.f, 180.f, "%.1f grados");
        svd |= ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Si las calles de la foto no caen sobre las del mapa: Este / Norte mueven el punto "
                                                           "de la foto, Giro la rota. Cada mapa guarda su ajuste."));
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Ajuste a 0##sv0"))) {
            geo_settings.sv_off_e = geo_settings.sv_off_n = geo_settings.sv_rot_deg = 0.f;
            svm = svd = true;
        }
        if (svm && s_sv.has_pano) { // (the eye moves with the photo's spot now, not at the next hop)
            float wx = 0.f, wy = 0.f;
            if (sv_world(s_sv.pano.lat, s_sv.pano.lon, wx, wy)) {
                s_sv.px = wx + geo_settings.sv_off_e;
                s_sv.py = wy + geo_settings.sv_off_n;
                s_sv.placed_valid = false;
                s_sv.has_cov = false;
            }
        }
        if (svd) geo_offsets_save();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Buscar aca"))) {
            double lat = 0.0, lon = 0.0;
            if (sv_geo(ex - geo_settings.sv_off_e, ey - geo_settings.sv_off_n, lat, lon)) s_sv.loader.request(lat, lon, 50);
        }
        ImGui::SameLine();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Abrir en Google Maps"))) {
            double lat = 0.0, lon = 0.0;
            if (sv_geo(ex - geo_settings.sv_off_e, ey - geo_settings.sv_off_n, lat, lon)) app::streetview::open_in_browser(lat, lon, heading, pitch);
        }
        const std::string s = s_sv.loader.busy() || s_sv.err.empty() ? s_sv.loader.status() : s_sv.err;
        if (!s.empty()) ImGui::TextDisabled("%s", s.c_str());
    }
    ImGui::End();
};
