// Vista > Google 3D del tile: the photogrammetry mesh of Google Earth's 3D mode (buildings, trees, ground with
// their photos) around the active tile, as real 3D in the scene, to place objects and streets over it. Its height
// is matched to the map's terrain at the requested point (plus a manual nudge).
struct Google3dState {
    app::earth3d::Loader loader;
    std::vector<app::earth3d::NodeMesh> pending; // decoded, waiting for the GPU (a few per frame)
    std::vector<std::size_t> chunks;
    std::vector<std::shared_ptr<const app::earth3d::ExportPart>> kept; // the same parts, small, to export them
    int level = 19;
    float radius = 0.f; // 0 = the tile
    bool visible = true;
    float opacity = 1.f;
    // frame of the vertices: anchor in editor xy, heights relative to href
    bool has_anchor = false;
    float ax = 0.f, ay = 0.f;
    double href = 0.0;
    bool has_offset = false;
    double offset = 0.0; // editor z = ellipsoid height + offset
    double req_lat = 0.0, req_lon = 0.0;
    float req_x = 0.f, req_y = 0.f;
    std::size_t parts = 0;
};
static Google3dState s_g3;

// the mesh's place: the measured anchor plus the map's own manual alignment (geo_settings.g3_*, saved per map: each
// user lines it up with their aerial once), turned about the anchor
auto g3_world = [&]() {
    const float z = static_cast<float>(s_g3.href + s_g3.offset) + geo_settings.g3_off_z;
    return store_world_transposed(XMMatrixRotationZ(geo_settings.g3_rot_deg * 0.0174532925f) *
                                  XMMatrixTranslation(s_g3.ax + geo_settings.g3_off_e, s_g3.ay + geo_settings.g3_off_n, z));
};

auto g3_apply_matrices = [&]() {
    const auto wt = g3_world();
    for (const auto ch : s_g3.chunks) {
        renderer.set_chunk_world_matrix(ch, wt.data());
        renderer.set_chunk_visible(ch, s_g3.visible);
        renderer.set_chunk_opacity(ch, s_g3.opacity);
    }
};

auto g3_clear = [&]() {
    s_g3.loader.cancel();
    for (const auto ch : s_g3.chunks) renderer.release_chunk_gpu(ch);
    s_g3.chunks.clear();
    s_g3.kept.clear();
    s_g3.pending.clear();
    s_g3.has_anchor = false;
    s_g3.has_offset = false;
    s_g3.parts = 0;
};

auto g3_request = [&](float wx, float wy, float radius_m) {
    // classic map with no place on Earth yet: ask first (else it downloads lat/lon 0,0)
    if (map::detect_map_coord_kind(cfg.global) == map::MapCoordKind::Classic &&
        std::fabs(geo_settings.ref_lat) < 1e-4 && std::fabs(geo_settings.ref_lon) < 1e-4) {
        omsi::ui::map_hub::open_geo_ref(omsi::ui::map_hub::kGeoThenGoogle3d);
        return false;
    }
    double lat = 0.0, lon = 0.0;
    if (!sv_geo(wx, wy, lat, lon)) return false;
    g3_clear();
    s_g3.req_lat = lat;
    s_g3.req_lon = lon;
    s_g3.req_x = wx;
    s_g3.req_y = wy;
    app::earth3d::Request r;
    r.lat = lat;
    r.lon = lon;
    r.radius_m = radius_m;
    r.level = s_g3.level;
    s_g3.loader.request(r);
    return true;
};

#include "detail/modules/mod_google3d_export.inc.cpp"

auto draw_google3d = [&]() {
    auto& st = panel.imgui_state();
    static bool s_env = std::getenv("OMSI_GOOGLE3D") != nullptr; // (test: download the tile on start)
    static bool s_env_req = s_env;
    if (s_env) {
        s_env = false;
        st.google3d_open = true;
    }

    // take decoded parts; upload a few per frame
    {
        std::vector<app::earth3d::NodeMesh> got;
        if (s_g3.loader.take(got))
            for (auto& g : got) s_g3.pending.push_back(std::move(g));
    }
    if (!s_g3.pending.empty()) {
        // the linear lat/lon -> editor xy of the active tile, once per batch (sv_world reads the tile each call)
        double la0 = 0, lo0 = 0, la1 = 0, lo1 = 0;
        const bool lin = sv_geo(0.f, 0.f, la0, lo0) && sv_geo(1000.f, 1000.f, la1, lo1) && la1 != la0 && lo1 != lo0;
        const double kx = lin ? 1000.0 / (lo1 - lo0) : 0.0, ky = lin ? 1000.0 / (la1 - la0) : 0.0;
        auto to_xy = [&](double la, double lo, float& x, float& y) {
            x = static_cast<float>((lo - lo0) * kx);
            y = static_cast<float>((la - la0) * ky);
        };
        if (lin && !s_g3.has_anchor) {
            s_g3.has_anchor = true;
            s_g3.ax = s_g3.req_x;
            s_g3.ay = s_g3.req_y;
            s_g3.href = s_g3.pending.front().llh.size() >= 3 ? s_g3.pending.front().llh[2] : 0.0;
        }
        // height: the ground of the mesh near the requested point against the map's terrain there
        if (lin && !s_g3.has_offset) {
            std::vector<double> hs;
            for (const auto& p : s_g3.pending)
                for (std::size_t i = 0; i + 2 < p.llh.size(); i += 3) {
                    float x = 0.f, y = 0.f;
                    to_xy(p.llh[i], p.llh[i + 1], x, y);
                    const float dx = x - s_g3.req_x, dy = y - s_g3.req_y;
                    if (dx * dx + dy * dy < 40.f * 40.f) hs.push_back(p.llh[i + 2]);
                }
            if (hs.size() >= 20) {
                std::nth_element(hs.begin(), hs.begin() + static_cast<std::ptrdiff_t>(hs.size() / 20), hs.end());
                const double ground_h = hs[hs.size() / 20]; // 5th percentile: the street, not the roofs
                float gz = 0.f;
                if (camera.sample_ground_xy)
                    if (const auto g = camera.sample_ground_xy(s_g3.req_x, s_g3.req_y)) gz = *g;
                s_g3.offset = static_cast<double>(gz) - ground_h;
                s_g3.has_offset = true;
                omsi::log::info("google3d height offset=" + std::to_string(s_g3.offset) + " ground_h=" +
                                std::to_string(ground_h) + " gz=" + std::to_string(gz));
            }
        }
        // [PERF] at most ~3 ms of uploads a frame (6 parts with their textures took 60-400 ms: the camera stutter
        // while the Google 3D streams in); at least one part so it always progresses
        const auto g3_t0 = std::chrono::steady_clock::now();
        int budget = 6;
        auto g3_over = [&]() {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g3_t0).count() > 3.0;
        };
        while (lin && s_g3.has_offset && budget-- > 0 && !s_g3.pending.empty() && (budget == 5 || !g3_over())) {
            app::earth3d::NodeMesh p = std::move(s_g3.pending.back());
            s_g3.pending.pop_back();
            const std::size_t n = p.llh.size() / 3;
            std::vector<omsi::o3d::Vertex> v(n);
            for (std::size_t i = 0; i < n; ++i) {
                float x = 0.f, y = 0.f;
                to_xy(p.llh[3 * i], p.llh[3 * i + 1], x, y);
                v[i].position[0] = x - s_g3.ax;
                v[i].position[1] = y - s_g3.ay;
                v[i].position[2] = static_cast<float>(p.llh[3 * i + 2] - s_g3.href);
                v[i].normal[0] = v[i].normal[1] = v[i].normal[2] = 0.f;
                v[i].uv[0] = p.uv[2 * i];
                v[i].uv[1] = p.uv[2 * i + 1];
            }
            for (std::size_t t = 0; t + 2 < p.tris.size(); t += 3) {
                auto& A = v[p.tris[t]];
                auto& B = v[p.tris[t + 1]];
                auto& C = v[p.tris[t + 2]];
                const float ux = B.position[0] - A.position[0], uy = B.position[1] - A.position[1],
                            uz = B.position[2] - A.position[2];
                const float wx = C.position[0] - A.position[0], wy = C.position[1] - A.position[1],
                            wz = C.position[2] - A.position[2];
                float nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx;
                if (nz < 0.f) { // (double sided: the normal kept facing up/out for the light)
                    nx = -nx;
                    ny = -ny;
                    nz = -nz;
                }
                for (auto* q : {&A, &B, &C}) {
                    q->normal[0] += nx;
                    q->normal[1] += ny;
                    q->normal[2] += nz;
                }
            }
            for (auto& q : v) {
                const float l = std::sqrt(q.normal[0] * q.normal[0] + q.normal[1] * q.normal[1] + q.normal[2] * q.normal[2]);
                if (l > 1e-6f) {
                    q.normal[0] /= l;
                    q.normal[1] /= l;
                    q.normal[2] /= l;
                } else {
                    q.normal[2] = 1.f;
                }
            }
            gfx::dx12::set_thread_ignore_texture_max_edge(true);
            const bool ok = renderer.append_textured_mesh(v.data(), static_cast<std::uint32_t>(v.size()), p.tris.data(),
                                                          static_cast<std::uint32_t>(p.tris.size()), p.texture, 0u);
            gfx::dx12::set_thread_ignore_texture_max_edge(false);
            if (!ok) continue;
            const std::size_t ch = renderer.chunk_count() - 1;
            renderer.set_chunk_double_sided(ch, true);
            renderer.set_chunk_no_size_cull(ch, true);
            s_g3.chunks.push_back(ch);
            ++s_g3.parts;
            {
                auto e = std::make_shared<app::earth3d::ExportPart>();
                e->xyz.reserve(n * 3);
                for (const auto& q : v) e->xyz.insert(e->xyz.end(), {q.position[0], q.position[1], q.position[2]});
                e->uv = std::move(p.uv);
                e->tris = std::move(p.tris);
                e->texture = p.texture;
                s_g3.kept.push_back(std::move(e));
            }
            const auto wt = g3_world();
            renderer.set_chunk_world_matrix(ch, wt.data());
            renderer.set_chunk_visible(ch, s_g3.visible);
            if (s_g3.opacity < 0.999f) renderer.set_chunk_opacity(ch, s_g3.opacity);
        }
    }

    // the active tile: centre and size
    const auto active = centerkachel_as_active();
    float tsize = 300.f;
    if (const auto* m = world.tile_layout().find_grid(active.grid_x, active.grid_y)) tsize = m->size_meters;
    const auto to = map::tile_origin_xy(world.tile_layout(), active.grid_x, active.grid_y);
    const float tcx = to.first + tsize * 0.5f, tcy = to.second + tsize * 0.5f;

    if (omsi::ui::map_hub::take_geo_redo(omsi::ui::map_hub::kGeoThenGoogle3d)) g3_request(tcx, tcy, tsize * 0.75f);
    if (s_env_req && !s_g3.loader.busy()) {
        s_env_req = false;
        g3_request(tcx, tcy, tsize * 0.75f);
    }
    // (test: an aerial view over the tile once the mesh is in)
    static bool s_env_framed = false;
    if (std::getenv("OMSI_GOOGLE3D") && !s_env_framed && s_g3.chunks.size() >= 20 && !camera.fly_mode) {
        s_env_framed = true;
        camera.target_x = tcx;
        camera.target_y = tcy;
        camera.radius = (std::min)(camera.max_radius, tsize * 0.9f);
        camera.phi = 0.85f;
    }

    draw_g3_export_dialogs();
    if (!st.google3d_open) return;
    ImGui::SetNextWindowSize(ImVec2(340.f, 640.f), ImGuiCond_FirstUseEver);
    {
        // on the left, next to the side panel: the Inspector lives on the right
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + 390.f, vp->WorkPos.y + 56.f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(340.f, (std::min)(640.f, vp->WorkSize.y * 0.8f)), ImVec2(FLT_MAX, FLT_MAX)); // (the export at the end in sight)
    }
    // (###: the window keeps its place across languages and the old position saved over the Inspector is dropped)
    if (ImGui::Begin((std::string(omsi::ui::i18n::tr_lit("Google 3D (como Google Earth)")) + "###feditor_g3d").c_str(),
                     &st.google3d_open)) {
        ImGui::TextWrapped("%s", omsi::ui::i18n::tr_lit("Baja los edificios, arboles y terreno 3D de Google Earth y los pone "
                                                        "en la escena, alineados con el tile."));
        static const char* kLv[] = {"17 (rapido, ~150 m por bloque)", "18", "19 (recomendado)", "20 (maximo detalle)"};
        int li = (std::clamp)(s_g3.level - 17, 0, 3);
        if (ImGui::Combo(omsi::ui::i18n::tr_lit("Detalle"), &li, kLv, 4)) s_g3.level = 17 + li;
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Bajar 3D del tile actual"), ImVec2(-1.f, 0.f)))
            g3_request(tcx, tcy, tsize * 0.75f);
        omsi::ui::guide_mark("g3_get");
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        static float s_rad = 150.f;
        ImGui::SetNextItemWidth(120.f);
        ImGui::SliderFloat("##g3rad", &s_rad, 50.f, 500.f, "radio %.0f m");
        ImGui::SameLine();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Bajar alrededor de la camara"))) g3_request(ex, ey, s_rad);
        ImGui::Separator();
        if (ImGui::Checkbox(omsi::ui::i18n::tr_lit("Mostrar"), &s_g3.visible)) g3_apply_matrices();
        ImGui::SameLine();
        if (ImGui::SliderFloat(omsi::ui::i18n::tr_lit("Opacidad##g3"), &s_g3.opacity, 0.1f, 1.f, "%.2f")) g3_apply_matrices();
        if (ImGui::SliderFloat(omsi::ui::i18n::tr_lit("Ajuste de altura"), &geo_settings.g3_off_z, -30.f, 30.f, "%.1f m"))
            g3_apply_matrices();
        if (ImGui::IsItemDeactivatedAfterEdit()) geo_offsets_save();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Altura a 0"))) {
            geo_settings.g3_off_z = 0.f;
            g3_apply_matrices();
            geo_offsets_save();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Saca el ajuste manual de altura (vuelve a la altura medida sobre el terreno)."));
        ImGui::SameLine();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Altura absoluta 0"))) {
            // the mesh's own ground at z = 0 of the map (no matching to the terrain)
            geo_settings.g3_off_z = static_cast<float>(-s_g3.offset);
            g3_apply_matrices();
            geo_offsets_save();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Pone el 3D de Google a su altura real sobre el nivel del mar (Z = 0 del mapa)."));
        ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Desfase (mover el 3D para que coincida con la ortofoto):"));
        bool moved = false, done = false;
        moved |= ImGui::DragFloat(omsi::ui::i18n::tr_lit("Este##g3x"), &geo_settings.g3_off_e, 0.02f, -80.f, 80.f, "%.2f m");
        done |= ImGui::IsItemDeactivatedAfterEdit();
        moved |= ImGui::DragFloat(omsi::ui::i18n::tr_lit("Norte##g3y"), &geo_settings.g3_off_n, 0.02f, -80.f, 80.f, "%.2f m");
        done |= ImGui::IsItemDeactivatedAfterEdit();
        moved |= ImGui::DragFloat(omsi::ui::i18n::tr_lit("Giro##g3r"), &geo_settings.g3_rot_deg, 0.02f, -20.f, 20.f, "%.2f grados");
        done |= ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Gira el 3D alrededor del punto pedido (si las calles quedan en angulo con la ortofoto)."));
        if (moved) g3_apply_matrices();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Desfase a 0"))) {
            geo_settings.g3_off_e = geo_settings.g3_off_n = geo_settings.g3_rot_deg = 0.f;
            g3_apply_matrices();
            done = true;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("(se guarda en el mapa)"));
        if (done) geo_offsets_save();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Borrar el 3D de Google"))) g3_clear();
        ImGui::Separator();
        draw_g3_export_section();
        ImGui::Separator();
        const std::string s = s_g3.loader.status();
        if (!s.empty()) ImGui::TextDisabled("%s", s.c_str());
        if (!s_g3.chunks.empty() || !s_g3.pending.empty())
            ImGui::TextDisabled("%s %zu, %s %zu", omsi::ui::i18n::tr_lit("en escena:"), s_g3.chunks.size(),
                                omsi::ui::i18n::tr_lit("por subir:"), s_g3.pending.size());
        ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("3D e imagenes: Google. Uso personal / aprendizaje."));
    }
    ImGui::End();
};
