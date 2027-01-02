// "Ajustes del editor": every option of the editor in one window, by page. Included by map_editor_imgui_panel.cpp.
// Everything applies at once and is saved with the other preferences (omsi_f4_editor.cfg); the tile radius and the
// texture limit, which reload things, apply when the control is released.

namespace settings_ui {

constexpr float kLabelW = 230.f;
constexpr float kCtlW = 250.f;

inline void section(const char* t) {
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
    ImGui::SeparatorText(t);
    ImGui::PopStyleColor();
}

inline void help(const char* t) {
    if (t && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(380.f);
        ImGui::TextUnformatted(t);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

inline void label(const char* t, const char* tip = nullptr) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(t);
    help(tip);
    ImGui::SameLine(kLabelW);
    ImGui::SetNextItemWidth(kCtlW);
}

inline bool check(const char* t, bool* v, const char* tip = nullptr) {
    ImGui::PushID(t);
    label(t, tip);
    const bool c = ImGui::Checkbox("##v", v);
    help(tip);
    ImGui::PopID();
    return c;
}

// the chosen button: accent with dark text
inline void push_on() {
    ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(theme::accent));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.10f, 0.08f, 0.06f, 1.f));
}

// a row of buttons, one of them on
inline bool segmented(const char* t, int* v, const int* values, const char* const* names, int n, const char* tip = nullptr) {
    ImGui::PushID(t);
    label(t, tip);
    bool changed = false;
    const float gap = 3.f, w = (kCtlW + 40.f - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    for (int i = 0; i < n; ++i) {
        if (i) ImGui::SameLine(0.f, gap);
        const bool on = *v == values[i];
        if (on) push_on();
        if (ImGui::Button(names[i], ImVec2(w, 0.f)) && !on) {
            *v = values[i];
            changed = true;
        }
        if (on) ImGui::PopStyleColor(3);
        help(tip);
    }
    ImGui::PopID();
    return changed;
}

// live = applied while dragging; true once released (time to save)
inline bool slider(const char* t, float* v, float lo, float hi, const char* fmt, const char* tip = nullptr) {
    ImGui::PushID(t);
    label(t, tip);
    ImGui::SliderFloat("##v", v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp);
    const bool done = ImGui::IsItemDeactivatedAfterEdit();
    help(tip);
    ImGui::PopID();
    return done;
}

// 0..1 shown as a percentage, 0 = off
inline bool percent(const char* t, float* v, const char* tip = nullptr) {
    float p = *v * 100.f;
    const bool done = slider(t, &p, 0.f, 100.f, p < 0.5f ? i18n::tr_lit("apagado") : "%.0f %%", tip);
    *v = p * 0.01f;
    return done;
}

inline bool near_eq(float a, float b) { return std::fabs(a - b) < 0.006f; }

} // namespace settings_ui

// Tile radius / visual radius: the run loop applies them (re-stream) and saves.
void fire_radii(const MapEditorImGuiArgs& args, int tiles, float visual_m) {
    auto* ui = args.editor_ui_settings;
    if (!ui) return;
    ui->editor_tile_radius = tiles;
    ui->editor_visual_radius_m = visual_m;
    EditorSidePanelState ev{};
    ev.apply_editor_options = true;
    ev.options_tile_radius = tiles;
    ev.options_visual_radius_m = visual_m;
    ev.options_union_pct = ui->union_ball_screen_pct;
    ev.options_grad_pct = ui->grad_circle_screen_pct;
    ev.options_vsync = ui->vsync;
    ev.options_vsync_set = false;
    fire(*args.panel, ev);
}

void set_texture_limit(const MapEditorImGuiArgs& args, const int edge) { // 0 = none
    auto& st = args.panel->imgui_state();
    if (st.tex_max_256 == (edge > 0) && (edge <= 0 || st.gfx.tex_edge == edge)) return;
    st.tex_max_256 = edge > 0;
    if (edge > 0) st.gfx.tex_edge = edge;
    EditorSidePanelState ev{};
    ev.reload_file_textures = true;
    ev.save_ui_settings = true;
    fire(*args.panel, ev);
}

void apply_quality_preset(const MapEditorImGuiArgs& args, int q) {
    auto& st = args.panel->imgui_state();
    const omsi::QualityPreset p = omsi::quality_preset(q);
    st.gfx.msaa = p.msaa;
    st.gfx.post_aa = p.post_aa;
    st.gfx.still_aa = p.still_aa;
    st.gfx.render_scale = p.render_scale;
    st.gfx.upscale = q <= 1 ? 0 : 1; // (the two for a PC without a real card: the enlarging pass costs its time)
    st.gfx.aniso = p.aniso;
    st.gfx.ao = p.ao;
    st.gfx.bloom = p.bloom;
    st.gfx.sharpen = p.sharpen;
    st.gfx.mirror_distance = p.mirror_distance;
    st.gfx.mirror_px = p.mirror_px;
    st.gfx.mirror_hz = p.mirror_hz;
    st.gfx.mirror_min_px = p.mirror_min_px;
    st.gfx.live_reflections = p.live_reflections;
    st.gfx.reflect_px = p.reflect_px;
    st.gfx.reflect_every = p.reflect_every;
    st.gfx.tree_density = p.tree_density;
    st.gfx.street_water = p.street_water < 0 ? 0 : (std::max)(1, st.gfx.street_water); // (flooding stays as chosen)
    st.gfx.street_water_quality = (std::max)(0, p.street_water);
    st.gfx.simple_shading = omsi::quality_simple(q);
    st.gfx.fixed_reflections = !omsi::quality_simple(q);
    st.show_sun_shadows = p.shadows;
    st.shadow_map_size = static_cast<std::uint32_t>(p.shadow_size);
    st.shadow_distance_m = p.shadow_distance_m;
    st.shaft_plus = p.shaft_plus;
    st.fog_enabled = p.fog;
    st.gfx.edge_fog = p.fog;
    st.wet_roads = p.wet_roads;
    st.parked_cars_on = p.parked_cars;
    st.ui_animations = p.ui_animations;
    st.ai_traffic_cars = p.ai_cars;
    if (args.editor_ui_settings) args.editor_ui_settings->min_screen_size_pct = p.min_screen_pct;
    set_texture_limit(args, p.tex_edge);
    fire_radii(args, p.tile_radius, p.visual_radius_m);
}

// The preset the settings are at now, -1 = none (changed by hand).
int current_quality_preset(const MapEditorImGuiArgs& args) {
    using settings_ui::near_eq;
    const auto& st = args.panel->imgui_state();
    const auto* ui = args.editor_ui_settings;
    if (!ui) return -1;
    for (int q = 0; q < omsi::kQualityPresetCount; ++q) {
        const omsi::QualityPreset p = omsi::quality_preset(q);
        if (st.gfx.simple_shading == omsi::quality_simple(q) && st.gfx.fixed_reflections != omsi::quality_simple(q) && st.gfx.msaa == p.msaa && st.gfx.post_aa == p.post_aa && st.gfx.still_aa == p.still_aa &&
            near_eq(st.gfx.render_scale, p.render_scale) && st.gfx.aniso == p.aniso && near_eq(st.gfx.ao, p.ao) &&
            near_eq(st.gfx.bloom, p.bloom) && near_eq(st.gfx.sharpen, p.sharpen) && st.tex_max_256 == (p.tex_edge > 0) &&
            (p.tex_edge <= 0 || st.gfx.tex_edge == p.tex_edge) &&
            st.show_sun_shadows == p.shadows && st.shadow_map_size == static_cast<std::uint32_t>(p.shadow_size) &&
            near_eq(st.shadow_distance_m, p.shadow_distance_m) && st.shaft_plus == p.shaft_plus && st.fog_enabled == p.fog &&
            st.wet_roads == p.wet_roads && near_eq(ui->editor_visual_radius_m, p.visual_radius_m) &&
            ui->editor_tile_radius == p.tile_radius && near_eq(ui->min_screen_size_pct, p.min_screen_pct) &&
            st.parked_cars_on == p.parked_cars)
            return q;
    }
    return -1;
}

// What suits this PC, by its card's memory, its RAM and its processors.
const graphics_card::Info& this_pc_card() {
    static const graphics_card::Info s_card = graphics_card::info();
    return s_card;
}
int this_pc_quality() {
    return omsi::recommended_quality(this_pc_card().own_mb, omsi::perf::total_ram_gb(), omsi::perf::usable_cpus());
}

// Panel state changed: markers rebuilt, preferences saved.
void settings_changed(EditorSidePanel& panel) {
    EditorSidePanelState ev{};
    ev.toggled_markers = true;
    ev.save_ui_settings = true;
    fire(panel, ev);
}

// Ajustes > Pantalla: the window, the whole monitor or a resolution of its own. Chosen first, done with the button.
void draw_display_settings() {
    using namespace settings_ui;
    namespace dm = ui::display;
    static dm::Choice s_want;
    static std::vector<dm::Mode> s_modes;
    static std::vector<ui::monitors::Monitor> s_mons;
    static bool s_touched = false;
    static double s_at = -100.0;
    static std::string s_modes_of = "?";
    if (ImGui::GetTime() - s_at > 1.0) { // (Windows takes its time to say it)
        s_at = ImGui::GetTime();
        s_mons = ui::monitors::list();
        if (!s_touched) s_want = dm::now();
    }
    const ui::monitors::Monitor* mon = nullptr;
    for (const auto& m : s_mons)
        if (m.key == s_want.monitor) mon = &m;
    if (!mon && !s_mons.empty()) mon = &s_mons.front(), s_want.monitor = mon->key;
    if (!mon) return;
    if (s_modes_of != s_want.monitor) s_modes = dm::modes(s_want.monitor), s_modes_of = s_want.monitor;

    int kind = static_cast<int>(s_want.kind);
    const int v[] = {0, 1, 2};
    const char* n[] = {i18n::tr_lit("Ventana"), i18n::tr_lit("Sin bordes"), i18n::tr_lit("Completa")};
    if (segmented(i18n::tr_lit("Modo de pantalla"), &kind, v, n, 3,
                  i18n::tr_lit("Sin bordes: ocupa todo el monitor con su resolución y se puede pasar rápido a otro programa.\n"
                               "Completa: usa la resolución y la frecuencia que elijas."))) {
        s_want.kind = static_cast<dm::Kind>(kind);
        s_touched = true;
    }
    if (s_mons.size() > 1) {
        ImGui::PushID("dmon");
        label(i18n::tr_lit("Monitor"));
        if (ImGui::BeginCombo("##v", mon->label.c_str())) {
            for (const auto& m : s_mons)
                if (ImGui::Selectable((m.label + "##" + m.key).c_str(), m.key == s_want.monitor)) s_want.monitor = m.key, s_touched = true;
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    const auto text = [](const int w, const int h) { return std::to_string(w) + " x " + std::to_string(h); };
    if (s_want.kind == dm::Kind::Exclusive) {
        if (s_modes.empty()) {
            ImGui::TextDisabled("%s", i18n::tr_lit("Este monitor no informa sus resoluciones."));
        } else if (std::find(s_modes.begin(), s_modes.end(), s_want.mode) == s_modes.end()) {
            // the monitor's own to begin with, at its highest rate
            const auto it = std::find_if(s_modes.begin(), s_modes.end(), [&](const dm::Mode& m) { return m.w == mon->w && m.h == mon->h; });
            s_want.mode = it != s_modes.end() ? *it : s_modes.front();
        }
    }
    if (s_want.kind != dm::Kind::Borderless && !(s_want.kind == dm::Kind::Exclusive && s_modes.empty())) {
        ImGui::PushID("dres");
        label(i18n::tr_lit("Resolución de pantalla"),
              i18n::tr_lit("En una ventana es el tamaño de su interior. Los que no entran en el monitor no aparecen."));
        if (ImGui::BeginCombo("##v", text(s_want.mode.w, s_want.mode.h).c_str())) {
            int lw = 0, lh = 0;
            for (const auto& m : s_modes) { // (sorted: the first of a size has the highest rate)
                if (m.w == lw && m.h == lh) continue;
                lw = m.w, lh = m.h;
                if (s_want.kind == dm::Kind::Window && (m.w > mon->ww || m.h > mon->wh - 30)) continue;
                if (ImGui::Selectable(text(m.w, m.h).c_str(), m.w == s_want.mode.w && m.h == s_want.mode.h)) s_want.mode = m, s_touched = true;
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    if (s_want.kind == dm::Kind::Exclusive && !s_modes.empty()) {
        const auto hz = [](const int f) { return f > 0 ? std::to_string(f) + " Hz" : std::string(i18n::tr_lit("La habitual")); };
        ImGui::PushID("dhz");
        label(i18n::tr_lit("Frecuencia"));
        if (ImGui::BeginCombo("##v", hz(s_want.mode.hz).c_str())) {
            for (const auto& m : s_modes)
                if (m.w == s_want.mode.w && m.h == s_want.mode.h && ImGui::Selectable(hz(m.hz).c_str(), m.hz == s_want.mode.hz))
                    s_want.mode.hz = m.hz, s_touched = true;
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    ImGui::BeginDisabled(!s_touched || (s_want.kind == dm::Kind::Exclusive && s_modes.empty()));
    if (ImGui::Button(i18n::tr_lit("Aplicar pantalla"))) {
        dm::ask(s_want);
        s_touched = false;
        s_at = ImGui::GetTime() + 0.5; // (read again once it is done)
    }
    ImGui::EndDisabled();
}

// After a change of resolution, over everything and with the settings closed too: back by itself when nobody can see it.
void draw_display_question() {
    int left = 0;
    if (!ui::display::confirming(left)) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowFocus();
    if (ImGui::Begin("###feditor_keep_display", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(i18n::tr_lit("¿Conservar cambios?"));
        ImGui::Text(i18n::tr_lit("Se vuelve a la pantalla anterior en %d s."), left);
        ImGui::Spacing();
        if (ImGui::Button(i18n::tr_lit("Conservar"), ImVec2(140.f, 30.f))) ui::display::keep();
        ImGui::SameLine();
        if (ImGui::Button(i18n::tr_lit("Volver"), ImVec2(140.f, 30.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ui::display::go_back();
    }
    ImGui::End();
}

void draw_options_editor(const MapEditorImGuiArgs& args) {
    using namespace settings_ui;
    draw_display_question();
    if (!args.panel || !args.editor_ui_settings) return;
    auto& panel = *args.panel;
    auto& st = panel.imgui_state();
    auto& ui = *args.editor_ui_settings;
    if (map_hub::take_settings_request()) st.options_editor_open = true;
    map_hub::keep_browser_behind(st.options_editor_open);
    if (!st.options_editor_open) {
        st.options_editor_seeded = false;
        return;
    }
    static int s_tiles = 1, s_visual = 300;
    static float s_scale = 1.f;
    static bool s_drag = false; // a reloading slider is held: do not read the live value back
    if (!s_drag) {
        s_tiles = (std::clamp)(ui.editor_tile_radius, 1, 20);
        s_visual = static_cast<int>(std::lround((std::clamp)(ui.editor_visual_radius_m, 0.f, 2000.f)));
        s_scale = st.gfx.render_scale;
    }
    s_drag = false;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(760.f, (std::min)(620.f, vp->WorkSize.y - 40.f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(720.f, 320.f), ImVec2(1200.f, 1600.f));
    const std::string title = std::string(i18n::tr_lit("Ajustes del editor")) + "###feditor_settings";
    if (!ImGui::Begin(title.c_str(), &st.options_editor_open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }

    static int s_page = 0;
    if (g_settings_page_request >= 0) s_page = (std::min)(g_settings_page_request, 6), g_settings_page_request = -1;
    const char* pages[] = {i18n::tr_lit("Gráficos"), i18n::tr_lit("Distancia y carga"), i18n::tr_lit("Ayudas visuales"),
                           i18n::tr_lit("Interfaz"), i18n::tr_lit("Sonido"), i18n::tr_lit("Tráfico y bus"),
                           i18n::tr_lit("Controles")};
    ImGui::BeginChild("##set_nav", ImVec2(160.f, 0.f), ImGuiChildFlags_None);
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.f, 0.5f));
    for (int i = 0; i < IM_ARRAYSIZE(pages); ++i)
        if (ImGui::Selectable((std::string("   ") + pages[i]).c_str(), s_page == i, 0, ImVec2(0.f, 28.f))) s_page = i;
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##set_page", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);

    bool changed = false; // panel state changed: markers rebuilt, preferences saved
    auto reset_button = [&]() {
        ImGui::Spacing();
        ImGui::Separator();
        return ImGui::Button(i18n::tr_lit("Restablecer esta página"));
    };

    if (s_page == 0) {
        auto& g = st.gfx;
        section(i18n::tr_lit("Calidad general"));
        {
            const char* names[] = {i18n::tr_lit("Mínima"), i18n::tr_lit("Muy baja"), i18n::tr_lit("Baja"), i18n::tr_lit("Media"), i18n::tr_lit("Alta"),
                                   i18n::tr_lit("Ultra")};
            const int now = current_quality_preset(args);
            const float w = (ImGui::GetContentRegionAvail().x - 4.f * 5.f) / 6.f;
            for (int q = 0; q < omsi::kQualityPresetCount; ++q) {
                if (q) ImGui::SameLine(0.f, 4.f);
                if (q == now) push_on();
                if (ImGui::Button(names[q], ImVec2(w, 30.f))) {
                    apply_quality_preset(args, q);
                    s_scale = g.render_scale; // (or the slider below puts the old one back)
                    changed = true;
                }
                if (q == now) ImGui::PopStyleColor(3);
                if (q == 0) guide_mark("quality_lowest");
                const omsi::QualityPreset p = omsi::quality_preset(q);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                    ImGui::SetTooltip(i18n::tr_lit("MSAA x%d, escala %d %%, texturas %s\nSombras %s, radio visual %d m, %d x %d tiles"), p.msaa,
                                      static_cast<int>(p.render_scale * 100.f + 0.5f),
                                      p.tex_edge > 0 ? (std::to_string(p.tex_edge) + " px").c_str() : i18n::tr_lit("completas"),
                                      p.shadows ? std::to_string(p.shadow_size).c_str() : i18n::tr_lit("no"),
                                      static_cast<int>(p.visual_radius_m), 2 * p.tile_radius + 1, 2 * p.tile_radius + 1);
                }
            }
            const auto& s_card = this_pc_card();
            const int best = this_pc_quality();
            if (ImGui::Button(i18n::tr_lit("Elegir según mi PC"))) {
                apply_quality_preset(args, best);
                s_scale = g.render_scale;
                changed = true;
            }
            guide_mark("quality_auto");
            ImGui::SameLine();
            ImGui::BeginDisabled(args.start_menu); // (it goes over a map)
            if (ImGui::Button(i18n::tr_lit("Probar velocidad"))) g_speed_test.request = true;
            ImGui::EndDisabled();
            guide_mark("speed_test");
            help(i18n::tr_lit("Recorre el mapa unos 25 segundos con tráfico, lluvia y noche, mide los FPS y te dice qué calidad anda bien en tu PC.\nNo cambia nada hasta que lo aceptes."));
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
            if (s_card.name.empty()) ImGui::Text(i18n::tr_lit("Recomendada: %s"), names[best]);
            else ImGui::Text(i18n::tr_lit("%s, %.1f GB. Recomendada: %s"), s_card.name.c_str(), static_cast<double>(s_card.own_mb) / 1024.0, names[best]);
            ImGui::TextUnformatted(now < 0 ? i18n::tr_lit("Personalizado: cambiaste algo respecto de los presets.")
                                           : i18n::tr_lit("Cambia todo lo de abajo, la distancia y la carga de tiles."));
            ImGui::PopStyleColor();
        }
        section("DirectX 12 / Vulkan / OpenGL");
        {
            // (the same choice as in the map browser: gfx_backend.txt, read when the editor starts)
            using gfx::backend::Kind;
            static Kind s_at_start = gfx::backend::saved();
            static Kind s_want = s_at_start;
            if (ImGui::IsWindowAppearing()) s_want = gfx::backend::saved(); // (it may have been changed there)
            const auto text = [](const Kind k) {
                std::string t = i18n::tr_lit(gfx::backend::label(k));
                if (k != Kind::Auto && k != Kind::Warp && !gfx::gpu::backend_works(gfx::backend::name(k)))
                    t += std::string("  ") + i18n::tr_lit("(falló al iniciar)");
                return t;
            };
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::BeginCombo("##backend", text(s_want).c_str())) {
                for (const Kind k : {Kind::Auto, Kind::D3D12, Kind::Vulkan, Kind::OpenGL, Kind::Warp})
                    if (ImGui::Selectable(text(k).c_str(), k == s_want)) {
                        gfx::backend::save(k);
                        s_want = gfx::backend::saved(); // (stays as it was if the folder cannot be written)
                    }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                ImGui::SetTooltip("%s", i18n::tr_lit("Se aplica la próxima vez que abras Feditor."));
            ImGui::TextDisabled("%s%s", i18n::tr_lit("Ahora se usa: "), i18n::tr_lit(gfx::backend::label(gfx::backend::active())));
            if (s_want != s_at_start) ImGui::TextDisabled("%s", i18n::tr_lit("Se usa la próxima vez que abras el editor."));
        }
        section(i18n::tr_lit("Placa de video"));
        {
            static std::vector<gfx::gpu::Card> s_cards;
            static std::string s_want, s_at_start;
            static bool s_read = false;
            if (!s_read) s_cards = gfx::gpu::cards(), s_want = s_at_start = gfx::gpu::chosen(), s_read = true;
            const char* const automatic = i18n::tr_lit("Automática");
            const auto pick = [&](const std::string& name) {
                gfx::gpu::choose(name);
                s_cards = gfx::gpu::cards();
                s_want = name;
            };
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::BeginCombo("##card", s_want.empty() ? automatic : s_want.c_str())) {
                if (ImGui::Selectable(automatic, s_want.empty())) pick({});
                const auto rows = s_cards; // (pick reads them again)
                for (std::size_t i = 0; i < rows.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i));
                    const std::string text = rows[i].failed ? rows[i].name + "  " + i18n::tr_lit("(falló al iniciar)") : rows[i].name;
                    if (ImGui::Selectable(text.c_str(), s_want == rows[i].name)) pick(rows[i].name);
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                ImGui::SetTooltip("%s", i18n::tr_lit("Automática usa la más rápida. Si una falla al iniciar, el editor sigue solo con otra."));
            if (s_want != s_at_start) ImGui::TextDisabled("%s", i18n::tr_lit("Se usa la próxima vez que abras el editor."));
        }
        section(i18n::tr_lit("Estilo de la imagen"));
        {
            const int v[] = {0, 1, 2, 3, 4};
            const char* n[] = {"OMSI", i18n::tr_lit("Natural"), i18n::tr_lit("Cálido"), i18n::tr_lit("Suave"), i18n::tr_lit("Vivo")};
            changed |= segmented(i18n::tr_lit("Estilo"), &g.style, v, n, 5,
                                 i18n::tr_lit("Colores y contraste de la vista 3D. No cambia el mapa.\nOMSI: tal cual. Suave: sombras abiertas y "
                                              "poco contraste, descansa la vista en sesiones largas."));
        }
        changed |= slider(i18n::tr_lit("Brillo"), &g.brightness, -1.f, 1.f, "%.2f");
        changed |= percent(i18n::tr_lit("Sombras de contacto"), &g.ao,
                           i18n::tr_lit("Oscurece suave donde los objetos tocan el suelo y las paredes: dejan de parecer flotando."));
        changed |= percent(i18n::tr_lit("Resplandor de luces"), &g.bloom);
        changed |= percent(i18n::tr_lit("Nitidez"), &g.sharpen);
        changed |= check(i18n::tr_lit("Sombreado simple"), &g.simple_shading,
                         i18n::tr_lit("Para PC sin placa de video: cada superficie se calcula con menos de la mitad del trabajo.\n"
                                      "Se pierden el relieve, los materiales PBR y el volumen de los árboles. Anda con cualquier otra opción."));
        ImGui::BeginDisabled(g.simple_shading);
        changed |= percent(i18n::tr_lit("Relieve de las texturas"), &g.relief,
                           i18n::tr_lit("Saca un normal map de cada textura: ladrillos, adoquines y juntas toman la luz.\n"
                                        "Para elegirlo por .sco o .sli: Herramientas > Relieve (normal map)."));
        changed |= check(i18n::tr_lit("Materiales PBR de las texturas"), &g.material_maps,
                         i18n::tr_lit("Muestra los mapas que hay al lado de cada textura (_nn, _height, _orm...): relieve, "
                                      "profundidad, brillo y metal.\nSe crean con el botón Materiales de un objeto o spline elegido."));
        changed |= check(i18n::tr_lit("Profundidad de paredes y calles"), &g.wall_shapes,
                         i18n::tr_lit("De cerca, las ventanas se ven hundidas y los ladrillos, adoquines, baldosas y molduras tienen volumen y sombra.\n"
                                      "Sale de la textura misma; los carteles y la pintura quedan planos."));
        ImGui::BeginDisabled(!g.wall_shapes && !g.material_maps);
        changed |= check(i18n::tr_lit("Detección realista del material"), &g.surface_detect,
                         i18n::tr_lit("Reconoce qué es cada textura (adoquín, ladrillo, teja, ripio, baldosa, cordón...) por su nombre y su dibujo y le da "
                                      "la profundidad real de ese material.\nCarteles, vidrios, árboles, personas y pintura quedan planos. Apagado: todas igual, como antes.\n"
                                      "Para corregir una textura: Herramientas > Relieve, nivel 0."));
        ImGui::EndDisabled();
        changed |= check(i18n::tr_lit("Interiores en las ventanas"), &g.window_rooms,
                         i18n::tr_lit("Detrás de cada ventana se ve una habitación distinta, con el sol que entra, y cada una prende y apaga su luz.\n"
                                      "Las ventanas se detectan por la textura de noche del edificio."));
        ImGui::EndDisabled();

        section(i18n::tr_lit("Bordes suaves (antialiasing)"));
        {
            const int v[] = {1, 2, 4, 8};
            const char* n[] = {i18n::tr_lit("No"), "x2", "x4", "x8"};
            changed |= segmented("MSAA", &g.msaa, v, n, 4,
                                 i18n::tr_lit("Suaviza los bordes de edificios, postes y árboles. x4 es el mejor equilibrio."));
            const int v2[] = {0, 1, 2};
            const char* n2[] = {i18n::tr_lit("No"), "FXAA", "SMAA"};
            changed |= segmented(i18n::tr_lit("Filtro final"), &g.post_aa, v2, n2, 3,
                                 i18n::tr_lit("Se suma al MSAA. FXAA: casi gratis, un poco más borroso. SMAA: más nítido."));
        }
        changed |= check(i18n::tr_lit("Refinar con la cámara quieta"), &g.still_aa,
                         i18n::tr_lit("Al soltar la cámara junta 16 imágenes en una: bordes casi perfectos sin costo al moverse."));
        {
            float pct = s_scale * 100.f;
            const float before = pct;
            const bool done = slider(i18n::tr_lit("Escala de render"), &pct, 25.f, 200.f, "%.0f %%",
                                     i18n::tr_lit("Menos de 100 %: más FPS, menos detalle. Más de 100 %: la imagen se calcula más grande y se reduce "
                                                  "(el mejor antialiasing y el más caro)."));
            if (pct != before) s_scale = std::round(pct / 5.f) * 0.05f; // (the enlargement's own steps, 1/1.5 and such, stay as they are)
            if (done) {
                g.render_scale = s_scale;
                changed = true;
            } else if (!near_eq(s_scale, g.render_scale)) {
                s_drag = true;
            }
        }
        section(i18n::tr_lit("Escalado de la imagen"));
        {
            const auto& fsr = gfx::upscale::status(gfx::upscale::Kind::Fsr);
            const auto& dlss = gfx::upscale::status(gfx::upscale::Kind::Dlss);
            const struct {
                const char* name;
                const char* why; // not there: grey, and this says so
            } way[] = {{i18n::tr_lit("Simple"), nullptr},
                       {"FSR 1", nullptr},
                       {"FSR 3.1", fsr.usable ? nullptr : fsr.why},
                       {"DLSS", dlss.usable ? nullptr : dlss.why}};
            // (chosen on another PC, or before it broke: what draws in its place)
            const int shown = !way[g.upscale].why ? g.upscale : g.upscale == 3 && fsr.usable ? 2 : 1;
            const char* const tip = i18n::tr_lit("Cómo se agranda la imagen cuando la escala de render es menor a 100 %. La interfaz va siempre a resolución completa.\n"
                                                 "FSR 1 (AMD): sigue los contornos y queda más nítida que la simple.\n"
                                                 "FSR 3.1 (AMD): junta varios cuadros y recupera más detalle, pero cuesta más. Reemplaza al MSAA y al filtro final, "
                                                 "y lo que se mueve rápido puede dejar un rastro leve.\n"
                                                 "DLSS (NVIDIA RTX): experimental, sin probar en una placa RTX. Funciona parecido a FSR 3.1; con la escala al 100 % sólo alisa los bordes (DLAA).");
            ImGui::PushID("upscale");
            label(i18n::tr_lit("Escalador"), tip);
            const float w = (kCtlW + 40.f - 3.f * 3.f) / 4.f;
            for (int i = 0; i < 4; ++i) {
                if (i) ImGui::SameLine(0.f, 3.f);
                const bool on = shown == i;
                ImGui::BeginDisabled(way[i].why != nullptr);
                if (on) push_on();
                if (ImGui::Button(way[i].name, ImVec2(w, 0.f)) && g.upscale != i) g.upscale = i, changed = true;
                if (on) ImGui::PopStyleColor(3);
                ImGui::EndDisabled();
                help(way[i].why ? i18n::tr_lit(way[i].why) : tip);
            }
            // (an NVIDIA card without the files: which ones, and where NVIDIA has them)
            if (gfx::streamline::files_missing()) {
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextDisabled("%s", i18n::tr_lit(dlss.why));
                ImGui::PopTextWrapPos();
                if (ImGui::Button(i18n::tr_lit("Página de NVIDIA")))
                    ShellExecuteW(nullptr, L"open", L"https://github.com/NVIDIA-RTX/Streamline/releases", nullptr, nullptr, SW_SHOWNORMAL);
            } else if (g.upscale == 3 && dlss.usable) {
                ImGui::TextDisabled("%s", i18n::tr_lit("DLSS es experimental: si algo se ve mal, elegí FSR 3.1."));
            }
            ImGui::PopID();
            // the usual steps, per side
            const float steps[] = {1.f, 1.f / 1.3f, 1.f / 1.5f, 1.f / 1.7f, 0.5f};
            int at = -1;
            for (int i = 0; i < 5; ++i)
                if (near_eq(g.render_scale, steps[i])) at = i;
            const int sv[] = {0, 1, 2, 3, 4};
            const char* sn[] = {i18n::tr_lit("No"), "1,3x", "1,5x", "1,7x", "2x"};
            if (segmented(i18n::tr_lit("Ampliación"), &at, sv, sn, 5,
                          i18n::tr_lit("Cuánto más chica se calcula la vista 3D, por lado.\n1,3x: ultra calidad. 1,5x: calidad. 1,7x: equilibrado. "
                                       "2x: rendimiento.\nMás ampliación: más FPS y menos detalle.")) &&
                at >= 0) {
                g.render_scale = s_scale = steps[at];
                s_drag = false;
                changed = true;
            }
            ImGui::BeginDisabled(g.upscale == 0 || (g.render_scale > 0.99f && !g.dynamic_scale && shown != 3));
            changed |= percent(i18n::tr_lit("Nitidez al ampliar"), &g.upscale_sharpen,
                               i18n::tr_lit("Reemplaza a la nitidez de arriba mientras la imagen se amplía."));
            ImGui::EndDisabled();
        }
        section(i18n::tr_lit("Texturas"));
        {
            const int v[] = {1, 2, 4, 8, 16};
            const char* n[] = {i18n::tr_lit("No"), "x2", "x4", "x8", "x16"};
            changed |= segmented(i18n::tr_lit("Filtro anisotrópico"), &g.aniso, v, n, 5,
                                 i18n::tr_lit("Calles y pisos nítidos vistos de costado."));
            int edge = st.tex_max_256 ? g.tex_edge : 0;
            const int ev[] = {128, 256, 512, 0};
            const char* en[] = {"128 px", "256 px", "512 px", i18n::tr_lit("Completas")};
            if (segmented(i18n::tr_lit("Tamaño de las texturas"), &edge, ev, en, 4,
                          i18n::tr_lit("Más chicas ahorran memoria de video y se ven más borrosas.")))
                set_texture_limit(args, edge);
            changed |= check(i18n::tr_lit("Mi bus siempre en resolución completa"), &g.bus_full_tex,
                             i18n::tr_lit("Las texturas del bus que manejás no se achican nunca, aunque falte memoria de video. Se aplica al poner el bus."));
        }
        section(i18n::tr_lit("Luz y sombras"));
        changed |= check(i18n::tr_lit("Sombras solares"), &st.show_sun_shadows);
        ImGui::BeginDisabled(!st.show_sun_shadows);
        {
            int size = static_cast<int>(st.shadow_map_size);
            const int v[] = {1024, 2048, 4096};
            const char* n[] = {i18n::tr_lit("Baja"), i18n::tr_lit("Media"), i18n::tr_lit("Alta")};
            if (segmented(i18n::tr_lit("Calidad de sombras"), &size, v, n, 3)) {
                st.shadow_map_size = static_cast<std::uint32_t>(size);
                changed = true;
            }
            changed |= slider(i18n::tr_lit("Distancia de sombras"), &st.shadow_distance_m, 0.f, 3000.f,
                              st.shadow_distance_m > 0.f ? "%.0f m" : i18n::tr_lit("radio visual"),
                              i18n::tr_lit("Hasta donde llegan las sombras (0 = el radio visual). Mas lejos = sombras mas gruesas cerca."));
            changed |= check(i18n::tr_lit("Rayos de luz Plus (mas costoso)"), &st.shaft_plus);
        }
        ImGui::EndDisabled();
        section(i18n::tr_lit("Reflejos en vidrios y pintura"));
        changed |= check(i18n::tr_lit("Reflejos fijos de OMSI"), &g.fixed_reflections,
                         i18n::tr_lit("La imagen del cielo que traen los vidrios y la pintura. Apagado: sin ningún reflejo, y más FPS en PC sin placa de video."));
        ImGui::BeginDisabled(!g.fixed_reflections);
        changed |= check(i18n::tr_lit("Reflejos en tiempo real"), &g.live_reflections,
                         i18n::tr_lit("Los vidrios y la pintura reflejan el cielo, los árboles y los edificios que hay alrededor. "
                                      "Apagado: cada vehículo usa su imagen fija de OMSI."));
        guide_mark("live_reflections");
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!g.live_reflections || !g.fixed_reflections);
        {
            changed |= percent(i18n::tr_lit("Intensidad de los reflejos"), &g.reflect_amount);
            const int v[] = {128, 256, 512, 1024};
            const char* n[] = {"128", "256", "512", "1024"};
            changed |= segmented(i18n::tr_lit("Resolución de los reflejos"), &g.reflect_px, v, n, 4,
                                 i18n::tr_lit("Más alta: reflejos más nítidos. Más baja: más FPS."));
            const int v2[] = {1, 2, 4, 8, 16};
            const char* n2[] = {"1", "2", "4", "8", "16"};
            changed |= segmented(i18n::tr_lit("Actualizar cada tantos cuadros"), &g.reflect_every, v2, n2, 5,
                                 i18n::tr_lit("El entorno tiene seis lados y se redibuja uno por vez. "
                                              "1: siempre al día. 16: casi no cuesta, pero cambia de a saltos."));
            changed |= slider(i18n::tr_lit("Distancia de los reflejos"), &g.reflect_distance, 30.f, 400.f, "%.0f m",
                              i18n::tr_lit("Hasta dónde se reflejan los objetos. El suelo y las calles llegan siempre a 250 m por lo menos."));
        }
        ImGui::EndDisabled();
        section(i18n::tr_lit("Árboles"));
        {
            const int v[] = {0, 1, 2};
            const char* n[] = {i18n::tr_lit("Normales"), i18n::tr_lit("Tupidos"), i18n::tr_lit("Muy tupidos")};
            changed |= segmented(i18n::tr_lit("Copas de los árboles"), &g.tree_density, v, n, 3,
                                 i18n::tr_lit("Tupidos: los árboles cercanos tienen tronco redondo y hojas en todo el volumen de la copa. Muy tupidos: también los que están más lejos."));
            guide_mark("dense_trees");
            ImGui::BeginDisabled(g.tree_density < 1);
            changed |= check(i18n::tr_lit("Cada árbol con su forma"), &g.tree_shapes,
                             i18n::tr_lit("Copas irregulares, con ramas que salen y huecos, distintas de un árbol a otro. Cada árbol es siempre el mismo. No cambia el mapa. Necesita los árboles tupidos."));
            ImGui::EndDisabled();
        }
        section(i18n::tr_lit("Espejos del bus"));
        changed |= check(i18n::tr_lit("Espejos con imagen"), &g.mirrors,
                         i18n::tr_lit("Apagado: los espejos muestran su textura fija y no cuestan nada."));
        ImGui::BeginDisabled(!g.mirrors);
        changed |= check(i18n::tr_lit("Sombras en los espejos"), &g.mirror_shadows,
                         i18n::tr_lit("Sin sombras los espejos se dibujan más rápido."));
        changed |= slider(i18n::tr_lit("Distancia en los espejos"), &g.mirror_distance, 30.f, 800.f, "%.0f m",
                          i18n::tr_lit("Hasta dónde se ven los objetos y autos en los espejos. "
                                       "El suelo y las calles llegan siempre a 250 m por lo menos."));
        {
            const int v[] = {256, 512, 1024};
            const char* n[] = {"256", "512", "1024"};
            changed |= segmented(i18n::tr_lit("Resolución de los espejos"), &g.mirror_px, v, n, 3);
            const int v2[] = {5, 10, 15, 20, 30, 0};
            const char* n2[] = {"5", "10", "15", "20", "30", i18n::tr_lit("Todas")};
            changed |= segmented(i18n::tr_lit("Imágenes por segundo"), &g.mirror_hz, v2, n2, 6,
                                 i18n::tr_lit("Cuántas veces por segundo se actualiza cada espejo. "
                                              "Se dibuja uno por cuadro como mucho, y solo los que se ven."));
            int part = g.mirror_min_px >= 14 ? 16 : g.mirror_min_px >= 8 ? 8 : g.mirror_min_px >= 4 ? 5 : 3;
            const int v3[] = {16, 8, 5, 3};
            const char* n3[] = {i18n::tr_lit("Mínimo"), i18n::tr_lit("Bajo"), i18n::tr_lit("Medio"), i18n::tr_lit("Alto")};
            if (segmented(i18n::tr_lit("Detalle en los espejos"), &part, v3, n3, 4,
                          i18n::tr_lit("Las piezas que en el espejo quedarían más chicas que unos píxeles no se dibujan. "
                                       "Bajo: más FPS."))) {
                g.mirror_min_px = part;
                changed = true;
            }
        }
        ImGui::EndDisabled();
        section(i18n::tr_lit("Ambiente"));
        changed |= check(i18n::tr_lit("Niebla"), &st.fog_enabled);
        ImGui::BeginDisabled(!st.fog_enabled);
        changed |= check(i18n::tr_lit("Fundir el borde cargado"), &g.edge_fog,
                         i18n::tr_lit("Lo más lejano se disuelve en el horizonte en vez de cortarse de golpe."));
        ImGui::EndDisabled();
        changed |= check(i18n::tr_lit("Calle mojada con lluvia"), &st.wet_roads,
                         i18n::tr_lit("Cuando llueve (Clima), el asfalto, los adoquines y las veredas se\n"
                                      "oscurecen y reflejan el cielo, el sol y los faroles. Solo esas texturas\n"
                                      "(por el nombre); se mojan y secan de a poco. Casi no cuesta rendimiento."));
        ImGui::BeginDisabled(!st.wet_roads);
        {
            const int v[] = {0, 1, 2};
            const char* n[] = {i18n::tr_lit("Apagada"), i18n::tr_lit("Charcos"), i18n::tr_lit("Inundación")};
            changed |= segmented(i18n::tr_lit("Física del agua"), &g.street_water, v, n, 3,
                                 i18n::tr_lit("Cuando llueve, el agua corre por la forma real de la calle, se junta en los huecos y contra los cordones, "
                                              "y las ruedas la apartan.\nCharcos: los desagües se llevan lo que sobra. Inundación: si sigue lloviendo, la calle se tapa.\n"
                                              "Apagada: charcos dibujados, como antes."));
            ImGui::BeginDisabled(g.street_water == 0);
            const char* n2[] = {i18n::tr_lit("Baja"), i18n::tr_lit("Media"), i18n::tr_lit("Alta")};
            changed |= segmented(i18n::tr_lit("Calidad del agua"), &g.street_water_quality, v, n2, 3,
                                 i18n::tr_lit("El tamaño de las celdas en las que se calcula: 50, 40 o 30 cm. Llega a unos 50 m alrededor tuyo."));
            changed |= check(i18n::tr_lit("El agua frena al bus"), &g.street_water_drive,
                             i18n::tr_lit("El agua honda frena de a poco y, a velocidad, las ruedas agarran menos."));
            ImGui::EndDisabled();
        }
        ImGui::EndDisabled();
        section(i18n::tr_lit("Pantalla"));
        draw_display_settings();
        {
            bool v = ui.vsync;
            if (check(i18n::tr_lit("Sincronizacion vertical (VSync)"), &v, i18n::tr_lit("(limita FPS al Hz del monitor)"))) {
                ui.vsync = v;
                EditorSidePanelState ev{};
                ev.options_vsync = v;
                ev.options_vsync_set = true;
                fire(panel, ev);
            }
        }
        {
            const int v[] = {0, -1, 30, 40, 60, 90, 120};
            const char* n[] = {i18n::tr_lit("Sin límite"), i18n::tr_lit("El del monitor"), "30", "40", "60", "90", "120"};
            static bool s_own = false; // "Personalizado" was chosen: its slider stays while the value passes over the others
            int at = -1;
            for (int k = 0; k < IM_ARRAYSIZE(v); ++k)
                if (g.fps_limit == v[k]) at = k;
            const bool own = s_own || at < 0;
            const std::string own_text = std::string(i18n::tr_lit("Personalizado")) + ": " + std::to_string(g.fps_limit);
            ImGui::PushID("fps_limit");
            label(i18n::tr_lit("Límite de FPS"), i18n::tr_lit("Con VSync, un límite igual o mayor que el monitor no hace nada."));
            if (ImGui::BeginCombo("##v", own ? own_text.c_str() : n[at])) {
                for (int k = 0; k < IM_ARRAYSIZE(v); ++k)
                    if (ImGui::Selectable(n[k], !own && at == k)) g.fps_limit = v[k], s_own = false, changed = true;
                if (ImGui::Selectable(i18n::tr_lit("Personalizado"), own)) {
                    s_own = true;
                    if (g.fps_limit <= 0) g.fps_limit = 60;
                    changed = true;
                }
                ImGui::EndCombo();
            }
            if (own) {
                label("");
                ImGui::SliderInt("##own", &g.fps_limit, 20, 500, "%d FPS", ImGuiSliderFlags_AlwaysClamp);
                changed |= ImGui::IsItemDeactivatedAfterEdit();
            }
            ImGui::PopID();
        }
        changed |= check(i18n::tr_lit("Monitor de frecuencia variable"), &g.vrr,
                         i18n::tr_lit("FreeSync o G-Sync. Apaga la espera de VSync y frena un poco por debajo del monitor. "
                                      "Sólo si el monitor lo tiene y está encendido en Windows."));
        changed |= check(i18n::tr_lit("Mantener FPS"), &g.keep_fps,
                         i18n::tr_lit("Si el equipo no llega, hace menos seguido los reflejos, los espejos y los objetos con guion, y pone menos "
                                      "tráfico. Vuelve solo cuando sobra."));
        ImGui::BeginDisabled(!g.keep_fps);
        {
            const int v[] = {30, 60, 0};
            const char* n[] = {"30", "60", i18n::tr_lit("El del monitor")};
            changed |= segmented(i18n::tr_lit("FPS a mantener"), &g.keep_fps_target, v, n, 3);
            changed |= check(i18n::tr_lit("Escala automática"), &g.dynamic_scale,
                             i18n::tr_lit("Cuando la placa no llega, baja un rato la resolución de la vista 3D para sostener los FPS (parte de Mantener FPS). "
                                          "Se pierde algo de detalle mientras dura."));
            ImGui::BeginDisabled(!g.dynamic_scale);
            float low = g.dynamic_scale_min * 100.f;
            const bool low_done = slider(i18n::tr_lit("Lo más que puede bajar"), &low, 50.f, 100.f, "%.0f %%");
            g.dynamic_scale_min = low * 0.01f;
            changed |= low_done;
            ImGui::EndDisabled();
        }
        ImGui::EndDisabled();
        if (reset_button()) {
            const bool ed = g.edge_fog;
            g = {};
            g.edge_fog = ed;
            apply_quality_preset(args, omsi::kQualityHigh);
            changed = true;
        }
    } else if (s_page == 1) {
        section(i18n::tr_lit("Carga de tiles"));
        ImGui::PushID("tiles");
        label(i18n::tr_lit("Radio de tiles"), i18n::tr_lit("Cuántos tiles se cargan alrededor de la cámara. Más tiles usan más memoria y tardan más."));
        {
            const int side = 2 * s_tiles + 1;
            char f[48];
            std::snprintf(f, sizeof f, "%%d  (%d x %d)", side, side);
            ImGui::SliderInt("##v", &s_tiles, 1, 20, f, ImGuiSliderFlags_AlwaysClamp);
        }
        const bool tiles_done = ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemActive()) s_drag = true;
        ImGui::PopID();
        ImGui::PushID("vis");
        label(i18n::tr_lit("Radio visual"), i18n::tr_lit("Hasta dónde se dibujan los objetos."));
        ImGui::SliderInt("##v", &s_visual, 0, 2000, s_visual <= 0 ? i18n::tr_lit("sin limite") : "%d m", ImGuiSliderFlags_AlwaysClamp);
        const bool vis_done = ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemActive()) s_drag = true;
        ImGui::PopID();
        if (tiles_done || vis_done) {
            if (s_visual > 0) s_visual = (std::max)(50, (s_visual / 50) * 50);
            fire_radii(args, s_tiles, static_cast<float>(s_visual));
        }
        if (s_visual > 0 && s_visual > s_tiles * 300 + 150) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
            ImGui::TextWrapped(i18n::tr_lit("El radio visual pasa lo que se carga: para ver más lejos subí también el radio de tiles (%d m por tile)."), 300);
            ImGui::PopStyleColor();
        }
        section(i18n::tr_lit("Objetos chicos y lejanos"));
        if (slider(i18n::tr_lit("Tamano min. en pantalla"), &ui.min_screen_size_pct, 0.f, 5.f,
                   ui.min_screen_size_pct <= 0.f ? i18n::tr_lit("desactivado") : "%.2f %%",
                   i18n::tr_lit("SCO/SLI cuyo tamano proyectado sea menor a este % del alto de pantalla no se dibujan. 0 = desactivado.")))
            save_ui_prefs_now(args);
        if (reset_button()) {
            const omsi::QualityPreset p = omsi::quality_preset(omsi::kQualityHigh);
            ui.min_screen_size_pct = p.min_screen_pct;
            fire_radii(args, p.tile_radius, p.visual_radius_m);
        }
    } else if (s_page == 2) {
        section(i18n::tr_lit("Flechas y nodos"));
        changed |= check(i18n::tr_lit("Flechas spline"), &st.show_spline_ends);
        changed |= check(i18n::tr_lit("Flechas 3D (path + spline)"), &st.arrows_3d,
                         i18n::tr_lit("Una sola flecha 3D translucida en cada extremo, en vez de "
                                      "la flecha de spline y las esferas de path por separado."));
        changed |= check(i18n::tr_lit("Flechas XYZ (mover)"), &st.xyz_gizmo,
                         i18n::tr_lit("Flechas X (rojo), Y (verde), Z (azul) sobre el .sco / .sli "
                                      "seleccionado: arrastra una flecha para moverlo en ese eje."));
        changed |= check(i18n::tr_lit("Ocultar nodos"), &st.hide_nodes,
                         i18n::tr_lit("Sin nodos de spline ni de path: no se dibujan ni se pueden "
                                      "seleccionar o arrastrar."));
        float u = ui.union_ball_screen_pct * 100.f, c = ui.grad_circle_screen_pct * 100.f;
        bool save = slider(i18n::tr_lit("Bola de union (spline)"), &u, 0.5f, 10.f, "%.1f %%");
        save |= slider(i18n::tr_lit("Circulo de gradiente"), &c, 0.5f, 10.f, "%.1f %%");
        ui.union_ball_screen_pct = u * 0.01f;
        ui.grad_circle_screen_pct = c * 0.01f;
        section(i18n::tr_lit("Splines y paths"));
        {
            const int v[] = {0, 1};
            const char* n[] = {i18n::tr("paths.style.original"), i18n::tr("paths.style.modern")};
            changed |= segmented(i18n::tr("paths.style"), &st.path_style, v, n, 2);
        }
        changed |= check(i18n::tr_lit("Rails path"), &st.show_path_rails);
        changed |= check(i18n::tr_lit("Ocultar splines [onlyeditor] (malla)"), &st.hide_onlyeditor_splines);
        section(i18n::tr_lit("Objetos"));
        changed |= check(i18n::tr_lit("Punto en el origen del .sco seleccionado"), &st.show_sco_origin);
        changed |= check(i18n::tr_lit("Objetos onlyeditor"), &st.show_onlyeditor_objects,
                         i18n::tr_lit("Los objetos [onlyeditor] (entrypoints, ayudas del editor). "
                                      "No afecta a los autos del car park real."));
        changed |= check(i18n::tr_lit("Show carpark"), &st.show_carpark_helpers,
                         i18n::tr_lit("Las cajas de ayuda de los estacionamientos [carpark_p] junto a los autos reales."));
        changed |= check(i18n::tr_lit("Ver colisiones (wireframe)"), &st.show_collisions,
                         i18n::tr_lit("Dibuja las cajas de colision de cada objeto cercano, semitransparentes:\n"
                                      "naranja = collision_mesh, verde = boundingbox, rojo = poste (crashmode_pole).\n"
                                      "Sirve para ver objetos que chocan donde no deberian."));
        changed |= check(i18n::tr_lit("Semaforos x5"), &st.traffic_light_x5);
        if (save) save_ui_prefs_now(args);
        if (reset_button()) {
            const map::EditorUiSettings def{};
            st.show_spline_ends = def.show_spline_ends;
            st.arrows_3d = def.arrows_3d;
            st.xyz_gizmo = def.xyz_gizmo;
            st.hide_nodes = def.hide_nodes;
            st.path_style = def.path_style;
            st.show_path_rails = def.show_path_rails;
            st.hide_onlyeditor_splines = def.hide_onlyeditor_splines;
            st.show_sco_origin = def.show_sco_origin;
            st.show_onlyeditor_objects = def.show_onlyeditor_objects;
            st.show_carpark_helpers = st.show_collisions = st.traffic_light_x5 = false;
            ui.union_ball_screen_pct = def.union_ball_screen_pct;
            ui.grad_circle_screen_pct = def.grad_circle_screen_pct;
            changed = true;
        }
    } else if (s_page == 3) {
        auto& g = st.gfx;
        section(i18n::tr_lit("Interfaz"));
        {
            label(i18n::tr("menu.language"));
            const int cur = static_cast<int>(i18n::language());
            if (ImGui::BeginCombo("##lang", ui_lang_name(cur), ImGuiComboFlags_HeightLargest)) {
                for (int k = 0; k < i18n::kLangCount; ++k) {
                    const int l = i18n::lang_in_list(k);
                    if (ImGui::Selectable(ui_lang_name(l), l == cur) && l != cur) {
                        i18n::set_language(i18n::lang_from_int(l));
                        changed = true;
                    }
                    if (l == cur && ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        }
        changed |= check(i18n::tr_lit("Animaciones de interfaz"), &st.ui_animations,
                         i18n::tr_lit("Ventanas y menus aparecen con fundido suave, sombras y onda al hacer click."));
        changed |= check(i18n::tr_lit("Invertir el zoom"), &st.invert_zoom,
                         i18n::tr_lit("Al arrastrar con el botón derecho, el zoom va al revés, como en el editor original de OMSI."));
        {
            const int v[] = {0, 1, 2};
            const char* n[] = {i18n::tr_lit("Rueda"), i18n::tr_lit("Derecho"), i18n::tr_lit("Alt + derecho")};
            changed |= segmented(i18n::tr_lit("Botón para rotar la vista"), &st.camera_turn, v, n, 3,
                                 i18n::tr_lit("Con «Derecho», el zoom pasa a arrastrar con la rueda apretada. El clic derecho corto sigue llevando la vista a ese lugar."));
        }
        changed |= check(i18n::tr_lit("Mover la vista con WASD"), &st.camera_wasd,
                         i18n::tr_lit("W, A, S y D mueven la vista por el mapa; más rápido cuanto más lejos está. El autocompletado de la A pasa a Shift+A. No cambia el manejo ni la edición de mallas."));
        section(i18n::tr_lit("Accesibilidad"));
        {
            label(i18n::tr_lit("Filtro para daltonismo"),
                  i18n::tr_lit("Cambia los colores de la vista 3D para distinguir lo que se confunde. No cambia el mapa."));
            const char* f[] = {i18n::tr_lit("No"), i18n::tr_lit("Deuteranopia (verde)"), i18n::tr_lit("Protanopia (rojo)"),
                               i18n::tr_lit("Tritanopia (azul)"), i18n::tr_lit("Escala de grises")};
            changed |= ImGui::Combo("##cbf", &g.color_filter, f, 5);
            ImGui::BeginDisabled(g.color_filter == 0);
            changed |= percent(i18n::tr_lit("Intensidad del filtro"), &g.color_filter_amount);
            ImGui::EndDisabled();
            static float s_text = 0.f; // (applied once released: the slider would move under the mouse)
            static bool s_text_held = false;
            if (!s_text_held) s_text = g.text_scale * 100.f;
            if (slider(i18n::tr_lit("Tamaño del texto"), &s_text, 90.f, 140.f, "%.0f %%")) {
                g.text_scale = std::round(s_text / 5.f) * 0.05f;
                changed = true;
                s_text_held = false;
            } else {
                s_text_held = std::fabs(s_text - g.text_scale * 100.f) > 0.5f && ImGui::IsMouseDown(ImGuiMouseButton_Left);
            }
        }
        section(i18n::tr_lit("Rendimiento"));
        {
            const int v[] = {0, 2, 1};
            const char* n[] = {i18n::tr_lit("No"), i18n::tr_lit("Chico"), i18n::tr_lit("Completo")};
            changed |= segmented(i18n::tr_lit("Panel de rendimiento"), &g.perf_panel, v, n, 3,
                                 i18n::tr_lit("FPS, tiempos de CPU y GPU y memoria sobre la vista 3D. Atajo: Ctrl+Shift+O."));
        }
        changed |= check(i18n::tr_lit("No guardar registro (log)"), &g.no_log,
                         i18n::tr_lit("No escribe nada en el disco ni en la consola mientras usás el editor.\n"
                                      "Si vas a reportar un error, volvé a prenderlo antes: el registro ayuda a encontrarlo."));
        guide_mark("no_log");
        if (discord::available()) {
            section("Discord");
            changed |= check(i18n::tr_lit("Mostrar en Discord que uso Feditor"), &g.discord,
                             i18n::tr_lit("En tu perfil sale «Jugando a Feditor», con botones para bajarlo y entrar al Discord. No dice qué mapa ni qué archivos abrís."));
        }
        section(i18n::tr_lit("Teclado"));

        ImGui::BeginDisabled(args.start_menu); // (the editor's own window)
        const bool keys = ImGui::Button(i18n::tr_lit("Atajos…"));
        ImGui::EndDisabled();
        if (keys) {
            EditorSidePanelState ev{};
            ev.show_shortcuts_dialog = true;
            fire(panel, ev);
        }
    } else if (s_page == 4) {
        section(i18n::tr_lit("Sonidos del editor"));
        changed |= check(i18n::tr_lit("Sonidos al colocar y borrar"), &st.place_feedback);
        changed |= slider(i18n::tr_lit("Volumen"), &st.place_feedback_volume, 0.f, 100.f, "%.0f %%");
        changed |= check(i18n::tr_lit("Sonidos de interfaz"), &st.ui_sounds,
                         i18n::tr_lit("Click suave al usar botones, pestanas, casillas y al abrir menus\n(usa el volumen de los sonidos del editor)."));
        if (g_options_sound) {
            section(i18n::tr_lit("Sonido del mapa"));
            g_options_sound();
        }
    } else if (s_page == 6) {
        if (g_options_controls) g_options_controls();
    } else {
        section(i18n::tr_lit("Trafico IA"));
        check(i18n::tr_lit("Trafico IA"), &st.ai_traffic_on,
              i18n::tr_lit("Trafico aleatorio del mapa (ailists.cfg) con la IA de openOMSI: "
                           "autos reales con sus scripts y animaciones, semaforos y prioridades."));
        ImGui::PushID("cars");
        label(i18n::tr_lit("Cantidad de autos"));
        ImGui::SliderInt("##v", &st.ai_traffic_cars, 5, 400, i18n::tr_lit("%d autos"), ImGuiSliderFlags_AlwaysClamp);
        ImGui::PopID();
        changed |= check(i18n::tr_lit("Car park real"), &st.parked_cars_on,
                         i18n::tr_lit("Activado: un auto real de la parklist en cada [carpark_p], "
                                      "como OMSI. Desactivado: las cajas comunes del editor."));
        if (g_options_traffic) {
            section(i18n::tr_lit("Comportamiento del tráfico"));
            g_options_traffic();
        }
        section(i18n::tr_lit("Bus"));
        check(i18n::tr_lit("Seguir bus IA"), &st.follow_ai_bus,
              i18n::tr_lit("La camara sigue a un bus de servicio al azar (horario del mapa)."));
        check(i18n::tr_lit("Entrypoint lleva el bus que manejo"), &st.ep_move_bus,
              i18n::tr_lit("Conduciendo: al elegir otro entrypoint, el bus en el que vas subido "
                           "se teletransporta ahi (solo ese bus, no los demas)."));
        section(i18n::tr_lit("Suspensión y ruedas"));
        changed |= check(i18n::tr_lit("Tope de suspensión"), &st.gfx.bus_susp_limit,
                         i18n::tr_lit("Al llegar al tope, las ruedas levantan el bus en vez de atravesar los tapa ruedas (como pasa en OMSI)."));
        guide_mark("susp_limit");
        ImGui::BeginDisabled(!st.gfx.bus_susp_limit);
        changed |= slider(i18n::tr_lit("Recorrido hasta el tope"), &st.gfx.bus_susp_cm, 2.f, 25.f, "%.0f cm",
                          i18n::tr_lit("Cuánto se puede hundir la suspensión desde donde el bus descansa parado."));
        check(i18n::tr_lit("Ver el bus en el tope"), &st.gfx.bus_susp_preview,
              i18n::tr_lit("Muestra el bus hundido hasta el tope, para ajustar el recorrido sin que la rueda toque la carrocería."));
        ImGui::EndDisabled();
        check(i18n::tr_lit("Ver ruedas en 3D"), &st.gfx.bus_wheel_view,
              i18n::tr_lit("Dibuja cada rueda simulada, cuánto está comprimida, dónde quedaría en el tope (naranja) y el suelo que siente."));
        changed |= check(i18n::tr_lit("Contacto fino de las ruedas"), &st.gfx.bus_tyre_fine,
                         i18n::tr_lit("A velocidad de ciudad las ruedas leen el suelo cada 12 cm: se sienten cordones y relieves chicos."));
        changed |= check(i18n::tr_lit("Nombre de los botones"), &st.gfx.bus_labels,
                         i18n::tr_lit("Con el manejo con mouse apagado (O), pasar el mouse por un botón del bus o de un objeto dice qué es."));
        section(i18n::tr_lit("Colisiones"));
        check(i18n::tr_lit("Bus con objetos"), &st.col_bus_objects,
              i18n::tr_lit("El bus choca con los objetos [fixed] del mapa (collision_mesh o boundingbox)."));
        check(i18n::tr_lit("Bus con IA (autos)"), &st.col_bus_ai, i18n::tr_lit("El bus choca con los autos de la IA."));
        changed |= check(i18n::tr_lit("Colisión precisa del bus"), &st.gfx.bus_precise,
                         i18n::tr_lit("El bus choca con su forma real, espejos incluidos, en vez de la caja que trae su archivo."));
        changed |= check(i18n::tr_lit("El bus se rompe al chocar"), &st.gfx.bus_damage,
                         i18n::tr_lit("Apagado: los choques no le hacen nada. Para arreglarlo: Ctrl+Shift+R manejando, o Reparar en la ventana de buses."));
        check(i18n::tr_lit("Ruedas chocan con cordones"), &st.col_bus_wheel_walls,
              i18n::tr_lit("Apagado: las ruedas suben / pasan por encima de cordones, bordes de splines y escalones\n"
                           "en vez de frenar el bus como una pared."));
        check(i18n::tr_lit("Peaton con objetos (F7)"), &st.col_walk,
              i18n::tr_lit("Caminando (modo peaton) no se atraviesan paredes ni objetos."));
    }
    if (args.start_menu && s_page >= 4) {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", i18n::tr_lit("El resto de esta página aparece con un mapa abierto."));
    }

    ImGui::EndChild();
    ImGui::End();
    if (changed) settings_changed(panel);
}
