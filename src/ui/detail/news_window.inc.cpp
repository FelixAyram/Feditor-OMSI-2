// What is new in this version: cards with a picture and, where there is something to try, a button that opens it and
// guides (include/ui/news_window.hpp). Included by map_editor_imgui_panel.cpp after ask_dialogs.inc.cpp.
// FEDITOR_TEST_NEWS=1 shows it in a test run and writes nothing down.

namespace news {

enum class Try { None, Line, Providers, Languages, Speed, Perf, Lowest, Google3d, NoLog };

struct Card {
    const char* picture; // assets/ui/news/<picture>.jpg or .png
    const char* title;
    const char* text;
    Try what;
};

struct State {
    bool open = false, focus = false;
    bool by_hand = false;
    bool shown = false; // the automatic one, this run
    int page = 0;
    int lang_before = -1;
    // the guide
    Try guide = Try::None;
    int step = 0, before = 0, lost = 0;
    ImVec2 bubble{320.f, 120.f};
};
inline State g;

inline std::vector<Card> cards() {
    using i18n::tr_lit;
    std::vector<Card> c = {
        {"line_map", tr_lit("Mapa desde una línea, más fácil"),
         tr_lit("Escribí tu ciudad, o solo el número de la línea, y elegí la tuya de la lista. El editor te lleva paso a paso hasta generar el mapa."), Try::Line},
        {"languages", tr_lit("Once idiomas nuevos"),
         tr_lit("Se cambia al instante y podés volver al anterior. También están en Ajustes > Interfaz."), Try::Languages},
        {"speed_test", tr_lit("Prueba de velocidad"),
         tr_lit("Recorre tu mapa unos 25 segundos, mide los FPS y te dice qué calidad anda bien en tu PC. No cambia nada hasta que lo aceptes."), Try::Speed},
        {"perf_panel", tr_lit("Panel de rendimiento"),
         tr_lit("FPS, tiempos de CPU y GPU y memoria sobre la vista 3D, completo o chico."), Try::Perf},
        {"lowest_quality", tr_lit("Calidad Mínima, para notebooks"),
         tr_lit("Para PCs con poca placa de video: menos detalle y menos distancia, a cambio de más FPS."), Try::Lowest},
        {"undo_selection", tr_lit("Deshacer sin perder la selección"),
         tr_lit("Al deshacer o rehacer, lo que tenías seleccionado sigue seleccionado y podés seguir trabajando con eso."), Try::None},
        {"google3d_export", tr_lit("Exportar el 3D de Google"),
         tr_lit("Guarda como malla .obj los edificios que bajaste, para abrirlos en Blender. Solo para uso personal y educativo: no los publiques en tus mapas."), Try::Google3d},
        {"no_log", tr_lit("Usar el editor sin registro"),
         tr_lit("Si querés, el editor no escribe ningún log en el disco. Volvé a prenderlo antes de reportar un error."), Try::NoLog},
    };
    // Windows is in one of the new languages and the editor was not: that card first
    static const bool s_first = i18n::lang_from_windows() >= static_cast<int>(i18n::Lang::It) &&
                                i18n::lang_from_windows() != static_cast<int>(i18n::language());
    if (s_first) std::rotate(c.begin(), c.begin() + 2, c.begin() + 3);
    return c;
}

// --- the guide -------------------------------------------------------------------------------------------------

struct Step {
    const char* mark;   // guide_mark() of the control; without it (or while it is not drawn) the window is framed
    const char* window; // "" = none
    const char* text;
    bool (*done)(const MapEditorImGuiArgs&); // goes on by itself, null = with the button
};

inline std::vector<Step> steps(Try what) {
    using i18n::tr_lit;
    switch (what) {
    case Try::Line:
        return {{"route_search", "###feditor_route",
                 tr_lit("Escribí tu ciudad o solo el número de la línea, por ejemplo 84, y buscá. Después elegí la tuya de la lista y seguí los pasos."), nullptr}};
    case Try::Providers:
        return {{"tile_photo", "###Editor OMSI",
                 tr_lit("En esta pestaña está la fuente de la foto aérea, y más abajo la de las alturas. Elegilas de la lista y bajalas con su botón."), nullptr}};
    case Try::Speed:
        return {{"speed_test", "###feditor_settings", tr_lit("Tocá acá y esperá unos 25 segundos. Al final elegís si usar la calidad recomendada."),
                 [](const MapEditorImGuiArgs&) { return g_speed_test.request || g_speed_test.running; }}};
    case Try::Perf:
        return {{"perf_button", "", tr_lit("Tocá los FPS para abrir el panel."),
                 [](const MapEditorImGuiArgs& a) { return a.panel->imgui_state().gfx.perf_panel != g.before; }},
                {"perf_button", "", tr_lit("Cada clic cambia entre completo, chico y apagado. También con Ctrl+Shift+O."), nullptr}};
    case Try::Lowest:
        return {{"quality_lowest", "###feditor_settings", tr_lit("Esta es la más liviana. Tocala y mirá los FPS."),
                 [](const MapEditorImGuiArgs& a) { return g.before != 0 && current_quality_preset(a) == 0; }},
                {"quality_auto", "###feditor_settings", tr_lit("Y este botón elige la que le conviene a tu PC."), nullptr}};
    case Try::Google3d:
        return {{"g3_get", "###feditor_g3d", tr_lit("Primero bajá los edificios del tile donde estás."), nullptr},
                {"g3_export", "###feditor_g3d", tr_lit("Cuando terminen de bajar, este botón los guarda como .obj en la carpeta que elijas."), nullptr}};
    case Try::NoLog: return {{"no_log", "###feditor_settings", tr_lit("Marcá esta casilla y el editor deja de escribir el registro."), nullptr}};
    default: return {};
    }
}

inline void stop_guide() {
    g.guide = Try::None;
    g_guide_target = {};
}

inline void start_guide(const MapEditorImGuiArgs& args, Try what) {
    auto& st = args.panel->imgui_state();
    stop_guide();
    g.guide = what;
    g.step = g.lost = 0;
    g.open = false;
    switch (what) {
    case Try::Line: map_hub::open_route_import(); break;
    case Try::Providers: args.panel->queue_imgui_tool_tab(static_cast<int>(EditorTool::Tile)); break;
    case Try::Perf: g.before = st.gfx.perf_panel; break;
    case Try::Speed:
    case Try::Lowest:
        g.before = current_quality_preset(args);
        st.options_editor_open = true;
        g_settings_page_request = 0;
        break;
    case Try::Google3d: st.google3d_open = true; break;
    case Try::NoLog:
        st.options_editor_open = true;
        g_settings_page_request = 3;
        break;
    default: break;
    }
}

inline void draw_guide(const MapEditorImGuiArgs& args) {
    const auto all = steps(g.guide);
    if (g.step >= static_cast<int>(all.size())) return stop_guide();
    const Step& s = all[static_cast<std::size_t>(g.step)];
    const auto next = [&] {
        g_guide_target = {};
        g.lost = 0;
        if (++g.step >= static_cast<int>(all.size())) stop_guide();
    };
    if (s.done && s.done(args)) return next();

    auto& t = g_guide_target;
    if (std::strcmp(t.wants, s.mark) != 0) {
        t = {};
        t.wants = s.mark;
    }
    const bool marked = ImGui::GetFrameCount() - t.frame <= 1;
    ImVec2 a, b;
    bool frame = true;
    if (marked) {
        a = t.a, b = t.b;
        frame = t.visible;
    } else {
        const ImGuiWindow* w = *s.window ? ImGui::FindWindowByName(s.window) : nullptr;
        if (!w || !(w->Active || w->WasActive) || w->Hidden) {
            if (++g.lost > 90) stop_guide(); // (its window was closed)
            return;
        }
        a = w->Pos, b = ImVec2(w->Pos.x + w->Size.x, w->Pos.y + w->Size.y);
    }
    g.lost = 0;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize(), gap = 12.f;
    if (frame) {
        const float k = 0.65f + 0.35f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.f), out = marked ? 4.f : 0.f;
        ImGui::GetForegroundDrawList()->AddRect(ImVec2(a.x - out, a.y - out), ImVec2(b.x + out, b.y + out),
                                                ImGui::GetColorU32(theme::rgb(theme::accent, k)), 8.f, 0, 3.f);
    }
    // beside a window, under (or over) a control
    ImVec2 p;
    if (marked) {
        p = ImVec2(a.x, b.y + gap);
        if (p.y + g.bubble.y > vp->Pos.y + vp->Size.y - 8.f) p.y = a.y - gap - g.bubble.y;
    } else {
        p = ImVec2(b.x + gap, a.y + fs * 3.f);
        if (p.x + g.bubble.x > vp->Pos.x + vp->Size.x - 8.f) p.x = a.x - gap - g.bubble.x;
        if (p.x < vp->Pos.x) p = ImVec2(b.x - g.bubble.x - gap, b.y - g.bubble.y - fs * 4.f); // (no room: inside, over its foot)
    }
    p.x = (std::max)(vp->Pos.x + 8.f, (std::min)(p.x, vp->Pos.x + vp->Size.x - g.bubble.x - 8.f));
    p.y = (std::max)(vp->Pos.y + 8.f, (std::min)(p.y, vp->Pos.y + vp->Size.y - g.bubble.y - 8.f));
    ImGui::SetNextWindowPos(p, ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(fs * 22.f, 0.f), ImVec2(fs * 22.f, vp->Size.y));
    ImGui::PushStyleColor(ImGuiCol_Border, theme::rgb(theme::accent));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    const bool vis = ImGui::Begin("##feditor_news_guide", nullptr,
                                  ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    bool go_on = false, close = false, back = false;
    if (vis) {
        if (ImGui::GetCurrentContext()->OpenPopupStack.Size == 0) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        if (all.size() > 1) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
            ImGui::Text(i18n::tr_lit("Paso %d de %d"), g.step + 1, static_cast<int>(all.size()));
            ImGui::PopStyleColor();
        }
        ImGui::TextWrapped("%s", s.text);
        ImGui::Spacing();
        const bool last = g.step + 1 == static_cast<int>(all.size());
        go_on = primary_button(last ? i18n::tr_lit("Listo##news") : i18n::tr_lit("Siguiente##news"));
        ImGui::SameLine();
        back = ImGui::Button(i18n::tr_lit("Volver a Novedades"));
        if (!last) {
            ImGui::SameLine();
            close = ImGui::Button(i18n::tr_lit("Cerrar##news"));
        }
        g.bubble = ImGui::GetWindowSize();
    }
    ImGui::End();
    if (back) {
        stop_guide();
        g.open = g.focus = g.by_hand = true;
    } else if (close) stop_guide();
    else if (go_on) next();
}

// --- the window ------------------------------------------------------------------------------------------------

// The card's picture, empty when it was not shipped.
inline const std::filesystem::path& picture_file(const char* name) {
    static std::map<std::string, std::filesystem::path> s_found;
    if (const auto it = s_found.find(name); it != s_found.end()) return it->second;
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto dir = std::filesystem::path(exe).parent_path() / L"assets" / L"ui" / L"news";
    std::filesystem::path f;
    for (const char* ext : {".jpg", ".png"}) {
        std::error_code ec;
        if (const auto p = dir / (std::string(name) + ext); f.empty() && std::filesystem::is_regular_file(p, ec)) f = p;
    }
    return s_found.emplace(name, f).first->second;
}

inline void draw_picture(const char* name, const ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y);
    ImGui::Dummy(size);
    dl->AddRectFilled(a, b, ImGui::GetColorU32(theme::rgb(theme::mantle)), 10.f);
    if (const auto& file = picture_file(name); !file.empty()) {
        const auto pv = texture_preview(file, 640);
        if (pv.id != 0) {
            dl->AddImageRounded(static_cast<ImTextureID>(pv.id), a, b, ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), IM_COL32_WHITE, 10.f);
            return;
        }
        if (!pv.failed) return; // (being read)
    }
    // no picture: a line with its stops
    const auto at = [&](float x, float y) { return ImVec2(a.x + size.x * x, a.y + size.y * y); };
    const ImU32 road = ImGui::GetColorU32(theme::rgb(theme::surface_hi)), line = ImGui::GetColorU32(theme::rgb(theme::accent, 0.7f)),
                hole = ImGui::GetColorU32(theme::rgb(theme::mantle));
    dl->PushClipRect(a, b, true);
    for (const float w : {26.f, 4.f})
        dl->AddBezierCubic(at(0.f, 0.72f), at(0.35f, 0.85f), at(0.55f, 0.15f), at(1.f, 0.3f), w > 10.f ? road : line, w, 48);
    for (const float k : {0.15f, 0.4f, 0.62f, 0.87f}) {
        const ImVec2 q = ImBezierCubicCalc(at(0.f, 0.72f), at(0.35f, 0.85f), at(0.55f, 0.15f), at(1.f, 0.3f), k);
        dl->AddCircleFilled(q, 9.f, line, 24);
        dl->AddCircleFilled(q, 4.5f, hole, 20);
    }
    dl->PopClipRect();
}

// One button for each new language, "change to it" in itself; the one of Windows first.
inline void language_buttons(const MapEditorImGuiArgs& args) {
    struct New {
        int l;
        const char* own;
    };
    static const std::vector<New> s_new = [] {
        using i18n::Lang;
        std::vector<New> v = {{static_cast<int>(Lang::Cs), "Přepnout na češtinu"},     {static_cast<int>(Lang::It), "Passa all'italiano"},
                              {static_cast<int>(Lang::Lb), "Op Lëtzebuergesch wiesselen"}, {static_cast<int>(Lang::Hu), "Váltás magyarra"},
                              {static_cast<int>(Lang::Nl), "Overschakelen naar Nederlands"}, {static_cast<int>(Lang::Pl), "Zmień na polski"},
                              {static_cast<int>(Lang::Ro), "Schimbă în română"},       {static_cast<int>(Lang::Tr), "Türkçeye geç"},
                              {static_cast<int>(Lang::Uk), "Перейти на українську"},   {static_cast<int>(Lang::Ja), "日本語に切り替える"},
                              {static_cast<int>(Lang::Ko), "한국어로 변경"}};
        const int win = i18n::lang_from_windows();
        std::stable_partition(v.begin(), v.end(), [&](const New& n) { return n.l == win; });
        return v;
    }();
    const int now = static_cast<int>(i18n::language());
    int to = -1, i = 0;
    const float gap = ImGui::GetStyle().ItemSpacing.x, w = (ImGui::GetContentRegionAvail().x - gap * 2.f) / 3.f;
    for (const New& n : s_new) {
        if (i++ % 3) ImGui::SameLine();
        char change[96];
        std::snprintf(change, sizeof change, i18n::tr_lit("Cambiar a %s"), ui_lang_name(n.l));
        // (no font with its letters: in the language of now, with its English name)
        const bool letters = std::strcmp(ui_lang_name(n.l), i18n::lang_name(n.l)) == 0;
        ImGui::BeginDisabled(n.l == now);
        if (ImGui::Button((std::string(letters ? n.own : change) + "###news_lang" + std::to_string(n.l)).c_str(), ImVec2(w, 0.f))) to = n.l;
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", change);
    }
    if (g.lang_before >= 0 && g.lang_before != now) {
        ImGui::SameLine();
        i18n::set_language(i18n::lang_from_int(g.lang_before)); // (in the words of the one who wants back)
        const std::string back = i18n::tr_lit("Volver al anterior");
        i18n::set_language(i18n::lang_from_int(now));
        if (primary_button((back + "###news_lang_back").c_str(), ImVec2(w, 0.f))) to = g.lang_before;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ui_lang_name(g.lang_before));
    }
    if (to < 0) return;
    if (to == g.lang_before) g.lang_before = -1;
    else if (g.lang_before < 0) g.lang_before = now; // (trying several: back to the one of the beginning)
    i18n::set_language(i18n::lang_from_int(to));
    settings_changed(*args.panel);
}

inline void draw_window(const MapEditorImGuiArgs& args) {
    const auto all = cards();
    const int n = static_cast<int>(all.size());
    g.page = (std::clamp)(g.page, 0, n - 1);
    const Card& c = all[static_cast<std::size_t>(g.page)];
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiStyle& sty = ImGui::GetStyle();
    const float fs = ImGui::GetFontSize();
    // the picture gives way on a low screen or with large letters
    const float ph = (std::max)(120.f, (std::min)({360.f, vp->Size.y - fs * 24.f, (vp->Size.x - 80.f) * 9.f / 16.f}));
    const float iw = ph * 16.f / 9.f, cw = (std::max)(iw, (std::min)(fs * 38.f, vp->Size.x - 80.f)), win_w = cw + sty.WindowPadding.x * 2.f;
    if (g.focus) ImGui::SetNextWindowFocus(), g.focus = false;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(win_w, 0.f), ImVec2(win_w, vp->Size.y));
    char title[128];
    std::snprintf(title, sizeof title, i18n::tr_lit("Novedades de Feditor %s"), omsi::updater::kNewsVersion);
    Try start = Try::None;
    if (asks::begin((std::string(title) + "###feditor_news").c_str(), &g.open)) {
        const ImVec2 at = ImGui::GetCursorPos();
        ImGui::SetCursorPosX(at.x + (cw - iw) * 0.5f);
        draw_picture(c.picture, ImVec2(iw, ph));
        ImGui::Spacing();
        if (ImFont* f = ui_font_title()) ImGui::PushFont(f);
        ImGui::TextUnformatted(c.title);
        if (ui_font_title()) ImGui::PopFont();
        ImGui::TextWrapped("%s", c.text);
        ImGui::Spacing();
        if (c.what == Try::Languages) language_buttons(args);
        else if (c.what != Try::None && primary_button(i18n::tr_lit("Probar##news"), ImVec2(fs * 9.f, 0.f))) start = c.what;
        // the foot stays where it is from card to card
        ImGui::SetCursorPosY((std::max)(ImGui::GetCursorPosY(), at.y + ph + fs * 7.f + ImGui::GetFrameHeight() * 2.f));
        ImGui::Separator();
        ImGui::Spacing();
        const ImVec2 foot = ImGui::GetCursorPos();
        const float bw = fs * 8.f, bh = ImGui::GetFrameHeight(), dot = fs;
        const int was = g.page;
        ImGui::BeginDisabled(was == 0);
        if (ImGui::Button(i18n::tr_lit("Anterior##news"), ImVec2(bw, 0.f))) --g.page;
        ImGui::EndDisabled();
        const float x0 = foot.x + (cw - dot * static_cast<float>(n)) * 0.5f;
        for (int i = 0; i < n; ++i) {
            ImGui::PushID(i);
            ImGui::SetCursorPos(ImVec2(x0 + dot * static_cast<float>(i), foot.y));
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##dot", ImVec2(dot, bh))) g.page = i;
            const bool hov = ImGui::IsItemHovered();
            if (hov) ImGui::SetTooltip("%s", all[static_cast<std::size_t>(i)].title);
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + dot * 0.5f, p.y + bh * 0.5f), i == was || hov ? 5.f : 4.f,
                                                        ImGui::GetColorU32(theme::rgb(i == was ? theme::accent : hov ? theme::muted : theme::disabled)), 16);
            ImGui::PopID();
        }
        ImGui::SetCursorPos(ImVec2(foot.x + cw - bw, foot.y));
        if (was + 1 < n) {
            if (primary_button(i18n::tr_lit("Siguiente##news"), ImVec2(bw, 0.f))) ++g.page;
        } else if (primary_button(i18n::tr_lit("Listo##news"), ImVec2(bw, 0.f))) g.open = false;
    }
    ImGui::End();
    if (start != Try::None) start_guide(args, start);
}

// Ayuda > Novedades
inline void open_by_hand() {
    stop_guide();
    g.open = g.focus = g.by_hand = g.shown = true;
    g.page = 0;
    omsi::updater::news_seen();
}

// Before asks::draw(): its questions wait until this is over.
inline void draw(const MapEditorImGuiArgs& args) {
    if (!args.panel || !args.editor_ui_settings || args.beamng_mode) return;
    static const bool s_test = [] {
        const char* e = std::getenv("FEDITOR_TEST_NEWS");
        return e && *e && *e != '0';
    }();
    static const bool s_automated = [] {
        for (const char* k : {"OMSI_UI_SCRIPT", "OMSI_PERF_DRIVE", "OMSI_SHOT_CAM", "OMSI_BENCH_FLY", "OMSI_TEST_SPAWN_BUS"})
            if (const char* e = std::getenv(k); e && *e) return true;
        return false;
    }();
    AskFrame& f = g_ask_frame;
    const bool update_up = f.notice, testing = g_speed_test.request || g_speed_test.running || g_speed_test.finished;
    const bool pending = !g.shown && (s_test || (!s_automated && omsi::updater::news_pending()));
    if (pending || g.open || g.guide != Try::None) f.notice = true;
    if (f.driving) return; // (it comes back afterwards)

    static double s_since = 0.0; // nothing has been loading since
    if (!f.ready || f.map.empty()) s_since = ImGui::GetTime();
    if (pending && !g.open && g.guide == Try::None && !update_up && !testing && ImGui::GetTime() - s_since > 1.5 && !asks::something_open()) {
        g.shown = g.open = true;
        g.by_hand = false;
        if (!s_test) omsi::updater::news_seen();
    }
    if (g.guide != Try::None) draw_guide(args);
    else if (g.open && !testing && (g.by_hand || !update_up)) draw_window(args);
}

} // namespace news
