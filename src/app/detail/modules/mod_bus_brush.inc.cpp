    // ===== The driven bus through trees and bushes ===============================================================
    // (included by mod_omsi_bus.inc.cpp.) Its sections' boxes go to the renderer each frame: plants bend out of them and
    // no scenery shows inside (o3d/bus_brush_hlsl.inc). How much of the leaves it touches, and how fast, is what is heard.
    struct BusBrush {
        const void* of = nullptr;       // the bus `hull` was read from
        int precise = -2;
        float hull[6]{};                // least and greatest x y z of its precise outlines
        bool has_hull = false;
        float look_t = 1.f;             // since the plants were last looked through
        float touch = 0.f, side = 0.f;  // 0..1 of it in the leaves; -1 left .. 1 right
        float heard = 0.f;
        float hit_t = 1.f;
        std::unordered_set<std::int32_t> stems; // trees whose stem is under it now
    } bus_brush;
    auto bus_brush_frame = [&](OmsiBusInst* b, float dt) {
        using Box = std::remove_reference_t<decltype(renderer)>::BusBox;
        bus_wprefs_read();
        if (!b || !bus_wprefs.leaves) {
            renderer.set_bus_boxes(nullptr, 0);
            editor_sfx.brush(0.f, 0.f, 0.f);
            bus_brush.touch = bus_brush.heard = 0.f;
            bus_brush.stems.clear();
            return;
        }
        float kmh = 0.f;
        if (b->oo) {
            OoStatus st{};
            oo_status(b->oo, &st);
            kmh = st.speed_kmh;
        } else {
            kmh = bus_var(*b, "Velocity", 0.f);
        }
        std::array<Box, 4> boxes{};
        int n = 0;
        // m: the body's matrix (rows: right, forward, up, place); lo, hi: the box in its frame
        const auto add = [&](const float* m, const float* lo, const float* hi) {
            const float ground = std::hypot(m[4], m[5]), across = std::hypot(m[0], m[1]);
            if (n >= 4 || ground < 0.3f || across < 0.3f) return;
            // (a hand's width off the road: kerbs and what lies on the street stay)
            const float a[3] = {lo[0], lo[1], (std::max)(lo[2], 0.28f)};
            Box& o = boxes[static_cast<std::size_t>(n)];
            float c[3];
            for (int k = 0; k < 3; ++k) {
                c[k] = 0.5f * (a[k] + hi[k]);
                o.half[k] = 0.5f * (hi[k] - a[k]) - 0.03f;
                if (o.half[k] < 0.2f) return;
            }
            for (int k = 0; k < 3; ++k) o.centre[k] = m[12 + k] + c[0] * m[k] + c[1] * m[4 + k] + c[2] * m[8 + k];
            o.forward[0] = m[4] / ground, o.forward[1] = m[5] / ground;
            o.rise_along = m[6] / ground, o.rise_across = m[2] / across;
            o.speed = sim_paused ? 0.f : kmh / 3.6f;
            ++n;
        };
        {
            const auto& d = b->doc;
            float lo[3] = {d.bbox_center_x - d.bbox_half_x, d.bbox_offset_y - d.bbox_half_y, d.bbox_center_z - d.bbox_half_z};
            float hi[3] = {d.bbox_center_x + d.bbox_half_x, d.bbox_offset_y + d.bbox_half_y, d.bbox_center_z + d.bbox_half_z};
            if (b->oo) {
                // "Colisión precisa": its outlines, where they are inside the box of its file (they have the mirrors on)
                if (bus_brush.of != b || bus_brush.precise != b->precise_on) {
                    bus_brush.of = b;
                    bus_brush.precise = b->precise_on;
                    std::vector<float> l(oo_precise_lines(b->oo, nullptr, 0) * 6);
                    const std::size_t lines = l.empty() ? 0 : (std::min)(oo_precise_lines(b->oo, l.data(), l.size() / 6), l.size() / 6);
                    bus_brush.has_hull = lines > 0 && b->precise_on == 1;
                    for (int k = 0; k < 3; ++k) bus_brush.hull[k] = 1e9f, bus_brush.hull[3 + k] = -1e9f;
                    for (std::size_t i = 0; i < lines * 2; ++i)
                        for (std::size_t k = 0; k < 3; ++k) {
                            bus_brush.hull[k] = (std::min)(bus_brush.hull[k], l[i * 3 + k]);
                            bus_brush.hull[3 + k] = (std::max)(bus_brush.hull[3 + k], l[i * 3 + k]);
                        }
                }
                if (bus_brush.has_hull)
                    for (int k = 0; k < 3; ++k) lo[k] = (std::max)(lo[k], bus_brush.hull[k]), hi[k] = (std::min)(hi[k], bus_brush.hull[3 + k]);
                add(b->oo_body, lo, hi);
                float m[16]{}, bb[6]{};
                for (int s = 0; s < oo_section_count(b->oo); ++s) {
                    if (!oo_section_body(b->oo, s, m, bb)) continue;
                    const float slo[3] = {bb[3] - bb[0] * 0.5f, bb[4] - bb[1] * 0.5f, bb[5] - bb[2] * 0.5f};
                    const float shi[3] = {bb[3] + bb[0] * 0.5f, bb[4] + bb[1] * 0.5f, bb[5] + bb[2] * 0.5f};
                    add(m, slo, shi);
                }
            } else {
                const float h = b->heading_deg * 0.0174532925f, s = std::sin(h), c = std::cos(h);
                const float m[16] = {c, -s, 0.f, 0.f, s, c, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, b->x, b->y, b->z, 1.f};
                add(m, lo, hi);
            }
        }
        renderer.set_bus_boxes(boxes.data(), n);

        // what it touches, some ten times a second
        bus_brush.look_t += dt;
        bus_brush.hit_t += dt;
        const float ms = std::fabs(kmh) / 3.6f;
        if (bus_brush.look_t > 0.09f && dt > 0.f) {
            bus_brush.look_t = 0.f;
            const float was = bus_brush.touch;
            float sum = 0.f, right = 0.f;
            bool stem_hit = false;
            std::unordered_set<std::int32_t> stems;
            // one plant: its stem, its height and how far its leaves reach at a share of that height
            const auto meet = [&](float x, float y, float z, float height, float widest, std::int32_t id, auto&& reach) {
                for (int i = 0; i < n; ++i) {
                    const Box& o = boxes[static_cast<std::size_t>(i)];
                    const float dx = x - o.centre[0], dy = y - o.centre[1];
                    const float along = dx * o.forward[0] + dy * o.forward[1], across = dx * o.forward[1] - dy * o.forward[0];
                    const float off = std::hypot((std::max)(std::fabs(along) - o.half[1], 0.f), (std::max)(std::fabs(across) - o.half[0], 0.f));
                    if (off > widest) continue;
                    const float floor = o.centre[2] + along * o.rise_along - o.half[2];
                    float in = 0.f;
                    for (int k = 0; k < 8; ++k) {
                        const float up = (floor + (static_cast<float>(k) + 0.5f) * 0.25f * o.half[2] - z) / (std::max)(height, 0.1f);
                        if (up > 0.f && up < 1.f) in += std::clamp((reach(up) - off) / 0.8f, 0.f, 1.f) / 8.f;
                    }
                    if (in <= 0.f) continue;
                    sum += in;
                    right += across >= 0.f ? in : -in;
                    if (off <= 0.f && id != 0) {
                        stem_hit = stem_hit || bus_brush.stems.count(id) == 0;
                        stems.insert(id);
                    }
                }
            };
            for (const auto& cand : bus_obj_cands) {
                if (cand.idx >= edit_objects.size() || !cand.sco || !cand.sco->tree.valid) continue;
                const auto& o = edit_objects[cand.idx];
                if (o.id != cand.id || std::fabs(o.position.x - b->x) > 45.f || std::fabs(o.position.y - b->y) > 45.f) continue;
                const auto& t = cand.sco->tree;
                float height = t.height, aspect = t.ratio;
                if (o.obj_type == 4) {
                    if (o.tree_height > 0.01f) height = o.tree_height;
                    if (o.tree_aspect > 0.01f) aspect = o.tree_aspect;
                }
                const float half = 0.5f * editor::tree_billboard_width(height, aspect, t.width, t.ratio);
                const auto tex = tree_tex_cache.find(omsi::path_utf8(o.sco_path) + "|" + (!o.tree_texture.empty() ? o.tree_texture : t.texture));
                const auto sil = tex != tree_tex_cache.end() ? tree_silhouette(omsi::path_utf8(tex->second.lexically_normal())) : nullptr;
                const float z = o.position.z + (sco::skip_terrain_add(*cand.sco) ? 0.f : sample_terrain_editor_xy(o.position.x, o.position.y));
                meet(o.position.x, o.position.y, z, height, half, o.id, [&](float up) -> float {
                    if (sil && !sil->full) { // (the outline of its picture at that height)
                        const int row = std::clamp(static_cast<int>((1.f - up) * kTreeSilH), 0, kTreeSilH - 1);
                        float far_out = 0.f;
                        for (int c = 0; c < kTreeSilW; ++c)
                            if (sil->cell[static_cast<std::size_t>(row * kTreeSilW + c)])
                                far_out = (std::max)(far_out, std::fabs((static_cast<float>(c) + 0.5f) / kTreeSilW * 2.f - 1.f));
                        return far_out * half;
                    }
                    const float e = (up - 0.6f) / 0.4f;
                    return half * std::sqrt((std::max)(1.f - e * e, 0.f));
                });
            }
            // the plants that are meshes of their own
            for (int i = 0; i < n; ++i) {
                const Box& o = boxes[static_cast<std::size_t>(i)];
                const float r = std::hypot(o.half[0], o.half[1]);
                const float mn[3] = {o.centre[0] - r, o.centre[1] - r, o.centre[2] - o.half[2]}, mx[3] = {o.centre[0] + r, o.centre[1] + r, o.centre[2] + o.half[2]};
                std::array<float, 32 * 6> near_by{};
                const int found = renderer.plants_near(mn, mx, near_by.data(), 32);
                for (int k = 0; k < found; ++k) {
                    const float* p = near_by.data() + static_cast<std::size_t>(k) * 6;
                    // (a hedge is long: the place of it nearest to the bus)
                    const float half = 0.5f * (std::min)(p[3] - p[0], p[4] - p[1]);
                    const float x = (std::max)(p[0] + half, (std::min)(o.centre[0], p[3] - half)), y = (std::max)(p[1] + half, (std::min)(o.centre[1], p[4] - half));
                    if (half < 0.05f || half > 15.f) continue;
                    const float dx = x - o.centre[0], dy = y - o.centre[1];
                    const float along = dx * o.forward[0] + dy * o.forward[1], across = dx * o.forward[1] - dy * o.forward[0];
                    if (std::fabs(along) > o.half[1] + half || std::fabs(across) > o.half[0] + half) continue;
                    const float in = 0.8f * std::clamp((half - std::hypot((std::max)(std::fabs(along) - o.half[1], 0.f), (std::max)(std::fabs(across) - o.half[0], 0.f))) / 0.8f, 0.f, 1.f);
                    sum += in;
                    right += across >= 0.f ? in : -in;
                }
            }
            bus_brush.stems = std::move(stems);
            bus_brush.touch = std::clamp(sum, 0.f, 1.f);
            bus_brush.side = sum > 0.01f ? std::clamp(right / sum, -1.f, 1.f) : 0.f;
            float ex = 0.f, ey = 0.f, ez = 0.f;
            camera.eye_position(ex, ey, ez);
            const float d2 = (ex - b->x) * (ex - b->x) + (ey - b->y) * (ey - b->y);
            const bool in_cab = bus_drive_active && (bus_cam_mode == 1 || bus_cam_mode == 3);
            bus_brush.heard = static_cast<float>(bus_wprefs.leaves_volume) * 0.01f * (in_cab ? 0.65f : 1.f / (1.f + d2 / 1200.f));
            if (ms > 0.8f && !sim_paused && bus_brush.hit_t > 0.16f && (stem_hit || bus_brush.touch > was + 0.12f)) {
                bus_brush.hit_t = 0.f;
                const float loud = bus_brush.heard * std::clamp(ms / 11.f, 0.12f, 1.f) * (stem_hit ? 1.f : std::clamp(0.4f + bus_brush.touch, 0.f, 1.f));
                editor_sfx.play_own(stem_hit ? editor::SfxCue::LeafSnap : editor::SfxCue::LeafHit, loud, 0.9f + 0.2f * std::clamp(ms / 14.f, 0.f, 1.f));
            }
            static const bool tell = std::getenv("FEDITOR_BRUSH_LOG") != nullptr;
            if (tell && (bus_brush.touch > 0.f || was > 0.f))
                log::info("bus brush: touch=" + std::to_string(bus_brush.touch) + " side=" + std::to_string(bus_brush.side) + " m/s=" + std::to_string(ms) +
                          " stems=" + std::to_string(bus_brush.stems.size()) + " boxes=" + std::to_string(n));
        }
        const float fast = sim_paused || ms < 0.15f ? 0.f : std::pow(std::clamp(ms / 14.f, 0.f, 1.f), 0.75f);
        editor_sfx.brush(bus_brush.heard * std::sqrt(bus_brush.touch) * fast, 0.82f + 0.36f * std::clamp(ms / 20.f, 0.f, 1.f), 0.6f * bus_brush.side);
    };
    // The options, in Ajustes > Sonido and with the wheels
    auto bus_brush_options = [&]() {
        using omsi::ui::i18n::tr_lit;
        bus_wprefs_read();
        ImGui::PushID("hojas");
        bool save = ImGui::Checkbox(tr_lit("Los árboles se doblan al pasar con el bus"), &bus_wprefs.leaves);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("Las ramas se apartan y suenan según la velocidad y cuánto las toca el bus. Los demás objetos no se ven dentro del bus."));
        ImGui::BeginDisabled(!bus_wprefs.leaves);
        ImGui::SetNextItemWidth(240.f);
        ImGui::SliderInt(tr_lit("Volumen de las hojas"), &bus_wprefs.leaves_volume, 0, 100, "%d %%", ImGuiSliderFlags_AlwaysClamp);
        save = ImGui::IsItemDeactivatedAfterEdit() || save;
        ImGui::EndDisabled();
        if (save) bus_wprefs_write();
        ImGui::PopID();
    };
