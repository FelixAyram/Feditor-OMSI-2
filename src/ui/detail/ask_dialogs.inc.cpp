// The questions the editor asks by itself: "set the graphics for this PC?" (once per map) and the star (after some real
// use). Ordinary small windows: they take no focus and leave the view free. Included by map_editor_imgui_panel.cpp.

namespace asks {

constexpr int kStarFirstStart = 3;    // not before this start of the editor...
constexpr int kStarMinutes = 20;      // ...nor before this much editing in all
constexpr int kStarLaterStarts = 8;   // "later": this many starts further on
constexpr std::size_t kMapsKept = 300; // the oldest are forgotten

struct State {
    int starts = 0, minutes = 0, star_from = kStarFirstStart;
    bool star_never = false;
    std::vector<std::string> maps; // folder names (UTF-8) already asked about, oldest first
};

inline std::filesystem::path file() { return options::editor_ui_prefs_path().parent_path() / "feditor_asks.txt"; }

// key=value lines; the value is all that follows the first '=', so a folder may be called anything.
inline State read() {
    State s;
    std::ifstream f(file(), std::ios::binary);
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && l.back() == '\r') l.pop_back();
        const std::size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = l.substr(0, eq), v = l.substr(eq + 1);
        if (k == "map") {
            if (!v.empty()) s.maps.push_back(v);
        } else if (k == "starts") s.starts = (std::max)(0, std::atoi(v.c_str()));
        else if (k == "minutes") s.minutes = (std::max)(0, std::atoi(v.c_str()));
        else if (k == "star_from") s.star_from = (std::max)(kStarFirstStart, std::atoi(v.c_str()));
        else if (k == "star_never") s.star_never = v == "1";
    }
    return s;
}

// Read again before every change: a second editor may have written meanwhile. The file is replaced whole.
template <class F> void change(State& mem, F&& f) {
    State s = read();
    f(s);
    f(mem); // (kept for this run even where the folder cannot be written)
    if (s.maps.size() > kMapsKept) s.maps.erase(s.maps.begin(), s.maps.end() - static_cast<std::ptrdiff_t>(kMapsKept));
    const auto path = file();
    auto tmp = path;
    tmp += L".tmp";
    bool ok = false;
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        o << "starts=" << s.starts << "\r\nminutes=" << s.minutes << "\r\nstar_from=" << s.star_from
          << "\r\nstar_never=" << (s.star_never ? 1 : 0) << "\r\n";
        for (const auto& m : s.maps) o << "map=" << m << "\r\n";
        o.flush();
        ok = o.good();
    }
    std::error_code ec;
    if (ok) std::filesystem::rename(tmp, path, ec);
    if (!ok || ec) omsi::log::warn("feditor_asks.txt could not be written");
}

inline bool asked(const State& s, const std::string& map) { return std::find(s.maps.begin(), s.maps.end(), map) != s.maps.end(); }

// Another window with a title, a page over the whole view or a menu is up.
inline bool something_open() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    if (g.OpenPopupStack.Size > 0) return true;
    for (const ImGuiWindow* w : g.Windows) {
        if (!w->WasActive && !w->Active) continue;
        if (w->Flags & (ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_Popup)) continue;
        if (std::strstr(w->Name, "###feditor_ask") || std::strncmp(w->Name, "Debug##", 7) == 0) continue;
        if (!(w->Flags & ImGuiWindowFlags_NoTitleBar) || std::strncmp(w->Name, "##feditor_", 10) == 0) return true;
    }
    return false;
}

inline bool begin(const char* title, bool* open) {
    return ImGui::Begin(title, open,
                        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
}

inline const char* quality_name(const int q) {
    switch (q) {
    case 0: return i18n::tr_lit("Mínima");
    case 1: return i18n::tr_lit("Muy baja");
    case 2: return i18n::tr_lit("Baja");
    case 3: return i18n::tr_lit("Media");
    case 4: return i18n::tr_lit("Alta");
    default: return i18n::tr_lit("Ultra");
    }
}

// The speed test: its progress (modal, so the editor takes nothing meanwhile), then its result. true = one is up.
inline bool speed_test_windows(const MapEditorImGuiArgs& args) {
    auto& t = g_speed_test;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize();
    // (the view is what is being looked at: not darkened by the modal)
    static float s_dim = -1.f;
    float& dim = ImGui::GetStyle().Colors[ImGuiCol_ModalWindowDimBg].w;
    if (t.running && s_dim < 0.f) {
        s_dim = dim;
        dim = 0.f;
    } else if (!t.running && s_dim >= 0.f) {
        dim = s_dim;
        s_dim = -1.f;
    }
    const char* const popup = "###feditor_ask_speed";
    if (t.running && !ImGui::IsPopupOpen(popup)) ImGui::OpenPopup(popup);
    if (ImGui::IsPopupOpen(popup)) {
        const float w = fs * 24.f;
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.12f), ImGuiCond_Always, ImVec2(0.5f, 0.f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.f), ImVec2(w, vp->Size.y));
        if (ImGui::BeginPopupModal((std::string(i18n::tr_lit("Probando la velocidad de tu PC")) + popup).c_str(), nullptr,
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
            ImGui::Text(i18n::tr_lit("Calidad %s: %.0f FPS"), quality_name(t.quality), t.fps);
            ImGui::ProgressBar(t.progress, ImVec2(-1.f, 0.f), "");
            if (ImGui::Button(i18n::tr_lit("Cancelar (Esc)"), ImVec2(-1.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) t.cancel = true;
            if (!t.running) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        return true;
    }
    if (!t.finished) return t.running || t.request;
    const float w = fs * 25.f;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.4f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.f), ImVec2(w, vp->Size.y));
    bool open = true;
    if (begin((std::string(i18n::tr_lit("Prueba de velocidad")) + "###feditor_ask_result").c_str(), &open)) {
        float fps = 0.f;
        for (const auto& r : t.tries)
            if (r.quality == t.best) fps = r.avg;
        if (!t.measured) ImGui::TextWrapped(i18n::tr_lit("No se pudo medir. Por tu placa, la recomendada es %s."), quality_name(t.best));
        else if (t.good) ImGui::TextWrapped(i18n::tr_lit("Tu PC anda bien en %s: %.0f FPS."), quality_name(t.best), fps);
        else ImGui::TextWrapped(i18n::tr_lit("En %s da %.0f FPS: es la más liviana que probamos."), quality_name(t.best), fps);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
        for (const auto& r : t.tries) ImGui::Text(i18n::tr_lit("%s: %.0f FPS, en lo más pesado %.0f"), quality_name(r.quality), r.avg, r.low1);
        ImGui::PopStyleColor();
        ImGui::Spacing();
        const float gap = ImGui::GetStyle().ItemSpacing.x, bw = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
        if (primary_button(i18n::tr_lit("Usar esta"), ImVec2(bw, 0.f))) {
            apply_quality_preset(args, t.best);
            settings_changed(*args.panel);
            omsi::log::info("graphics set by the speed test: quality " + std::to_string(t.best));
            t.finished = false;
        }
        ImGui::SameLine(0.f, gap);
        if (ImGui::Button(i18n::tr_lit("Volver a la de antes"), ImVec2(bw, 0.f))) t.finished = false; // (it is back already)
    }
    ImGui::End();
    if (!open) t.finished = false;
    return true;
}

// true = answered (or closed)
inline bool graphics_window(const MapEditorImGuiArgs& args) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize(), w = fs * 27.f;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.4f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.f), ImVec2(w, vp->Size.y));
    bool open = true, done = false;
    if (begin((std::string(i18n::tr_lit("¿Ajustar los gráficos a tu PC?")) + "###feditor_ask_gfx").c_str(), &open)) {
        const auto& card = this_pc_card();
        const int best = this_pc_quality(), now = current_quality_preset(args);
        if (!card.name.empty() && card.own_mb > 0)
            ImGui::TextWrapped(i18n::tr_lit("Tu placa de video: %s, %.1f GB."), card.name.c_str(), static_cast<double>(card.own_mb) / 1024.0);
        else if (!card.name.empty())
            ImGui::TextWrapped(i18n::tr_lit("Tu placa de video: %s."), card.name.c_str());
        ImGui::TextWrapped(i18n::tr_lit("Calidad recomendada: %s. Ahora: %s."), quality_name(best), now < 0 ? i18n::tr_lit("personalizada") : quality_name(now));
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
        ImGui::TextWrapped("%s", i18n::tr_lit("Hace una prueba rápida de unos 25 segundos sobre el mapa y te dice qué calidad anda bien. Lo podés cambiar cuando quieras en Ajustes > Gráficos."));
        ImGui::PopStyleColor();
        ImGui::Spacing();
        const float gap = ImGui::GetStyle().ItemSpacing.x, bw = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
        if (primary_button(i18n::tr_lit("Ajustar automáticamente"), ImVec2(bw, 0.f))) {
            g_speed_test.request = true;
            done = true;
        }
        ImGui::SameLine(0.f, gap);
        if (ImGui::Button(i18n::tr_lit("Dejar como está"), ImVec2(bw, 0.f))) done = true;
    }
    ImGui::End();
    return done || !open;
}

// 0 = still open, 1 = later (or closed), 2 = never again (given, or not wanted). In the corner over the inspector.
inline int star_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize(), w = (std::min)(fs * 19.f, vp->Size.x * 0.4f);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x - 10.f, vp->Pos.y + vp->Size.y - fs * 2.6f - 116.f), ImGuiCond_Appearing, ImVec2(1.f, 1.f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.f), ImVec2(w, vp->Size.y));
    ImGui::SetNextWindowBgAlpha(0.97f);
    bool open = true;
    int r = 0;
    if (begin((std::string(i18n::tr_lit("¿Te gusta Feditor?")) + "###feditor_ask_star").c_str(), &open)) {
        ImGui::TextWrapped("%s", i18n::tr_lit("Una estrella en GitHub ayuda a que más gente lo encuentre."));
        ImGui::Spacing();
        if (primary_button(i18n::tr_lit("Dar una estrella"), ImVec2(-1.f, 0.f))) {
            ShellExecuteW(nullptr, L"open", L"https://github.com/FelixAyram/Feditor-OMSI-2", nullptr, nullptr, SW_SHOWNORMAL);
            r = 2;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Abre la página del proyecto en GitHub."));
        if (ImGui::Button(i18n::tr_lit("Más tarde"), ImVec2(-1.f, 0.f))) r = 1;
        if (ImGui::Button(i18n::tr_lit("No volver a preguntar"), ImVec2(-1.f, 0.f))) r = 2;
    }
    ImGui::End();
    return r == 0 && !open ? 1 : r;
}

// The very first start, once: what is worth knowing before the first change. true = read (or closed)
inline bool hello_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize(), w = (std::min)(fs * 30.f, vp->Size.x - 20.f);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.4f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.f), ImVec2(w, vp->Size.y));
    bool open = true, done = false;
    if (begin((std::string(i18n::tr_lit("Es la primera vez que abrís Feditor")) + "###feditor_ask_hello").c_str(), &open)) {
        for (const char* t : {i18n::tr_lit("Trabajás sobre una copia: OMSI ve tus cambios recién cuando guardás, y cada guardado deja un punto de restauración para volver atrás."),
                              i18n::tr_lit("La primera vez que se abre un mapa tarda más, porque se hace esa copia. Las siguientes son más rápidas."),
                              i18n::tr_lit("Para hacer un mapa nuevo con calles reales, elegí una línea de colectivo de cualquier ciudad: está en el menú Mapas.")})
            ImGui::Bullet(), ImGui::TextWrapped("%s", t);
        ImGui::Spacing();
        const float gap = ImGui::GetStyle().ItemSpacing.x, bw = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
        if (primary_button(i18n::tr_lit("Entendido"), ImVec2(bw, 0.f))) done = true;
        ImGui::SameLine(0.f, gap);
        if (ImGui::Button(i18n::tr_lit("Hacer un mapa nuevo"), ImVec2(bw, 0.f))) map_hub::open_route_import(), done = true;
    }
    ImGui::End();
    return done || !open;
}

inline void draw(const MapEditorImGuiArgs& args) {
    if (!args.panel || !args.editor_ui_settings || args.beamng_mode) return;
    if (speed_test_windows(args)) return;
    const AskFrame& f = g_ask_frame;
    // Tests and measurements are not asked, unless FEDITOR_TEST_ASK: 1 = the graphics question, star = the other one,
    // bench = the speed test straight away (BENCH_ lines in the log), hello = the first start's notice.
    static const int s_test = [] {
        const char* e = std::getenv("FEDITOR_TEST_ASK");
        return !e || !*e || *e == '0' ? 0 : std::strcmp(e, "star") == 0 ? 2 : std::strcmp(e, "bench") == 0 ? 3 : std::strcmp(e, "hello") == 0 ? 4 : 1;
    }();
    static const bool s_automated = [] {
        for (const char* k : {"OMSI_UI_SCRIPT", "OMSI_PERF_DRIVE", "OMSI_SHOT_CAM", "OMSI_BENCH_FLY", "OMSI_TEST_SPAWN_BUS"})
            if (const char* e = std::getenv(k); e && *e) return true;
        return false;
    }();
    if (f.map.empty() || (s_automated && s_test == 0)) return;

    static State s_mem = read();
    static bool s_counted = false;
    if (!s_counted) {
        s_counted = true;
        if (s_test == 0) change(s_mem, [](State& s) { ++s.starts; });
    }

    const ImGuiIO& io = ImGui::GetIO();
    const double now = ImGui::GetTime();
    // the map counts as open once nothing has been loading for a moment
    static std::string s_map;
    static double s_since = 0.0;
    static bool s_gfx = false, s_star = false, s_gfx_done = false, s_star_done = false;
    if (s_map != f.map) { // another map
        s_map = f.map;
        s_since = now;
        s_gfx = s_gfx_done = false;
    }
    if (!f.ready) s_since = now;
    const bool calm = f.ready && !f.driving && now - s_since > 2.5;

    static bool s_benched = false;
    if (s_test == 3 && calm && !s_benched) s_benched = g_speed_test.request = true;

    // minutes of real editing: the editor in front and the mouse or the keyboard used within the last minute
    if (!s_mem.star_never && s_mem.minutes < kStarMinutes && s_test == 0) {
        static double s_used = -1e9, s_secs = 0.0;
        if (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f || io.MouseWheel != 0.f || io.MouseDown[0] || io.MouseDown[1] ||
            io.MouseDown[2] || ImGui::IsAnyItemActive())
            s_used = now;
        if (calm && !io.AppFocusLost && now - s_used < 60.0) s_secs += (std::min)(io.DeltaTime, 0.5f);
        if (s_secs >= 60.0) {
            s_secs -= 60.0;
            change(s_mem, [](State& s) { ++s.minutes; });
        }
    }

    const bool want_gfx = !s_gfx_done && (s_test == 1 || (s_test == 0 && !asked(s_mem, s_map)));
    const bool want_star = !s_star_done && !want_gfx &&
                           (s_test == 2 || (s_test == 0 && !s_mem.star_never && s_mem.starts >= s_mem.star_from &&
                                            s_mem.minutes >= kStarMinutes));
    if (!s_gfx && want_gfx && calm && !f.notice && !something_open()) s_gfx = true;
    if (!s_star && want_star && calm && !f.notice && !something_open()) {
        s_star = true;
        // (closing the editor without an answer counts as "later")
        if (s_test == 0) change(s_mem, [](State& s) { s.star_from = s.starts + kStarLaterStarts; });
    }
    if (f.driving || f.notice) return; // (they come back afterwards)
    static bool s_hello = s_test == 4 || (s_test == 0 && s_mem.starts == 1); // (before the questions, which wait for it)
    if (s_hello) {
        if (calm && hello_window()) s_hello = false;
        return;
    }
    if (s_gfx) {
        if (graphics_window(args)) {
            s_gfx = false;
            s_gfx_done = s_star_done = true; // (one question per run is enough)
            change(s_mem, [&](State& s) {
                if (!asked(s, s_map)) s.maps.push_back(s_map);
            });
        }
    } else if (s_star && !something_open()) {
        if (const int r = star_window(); r != 0) {
            s_star = false;
            s_star_done = true;
            if (r == 2) change(s_mem, [](State& s) { s.star_never = true; });
        }
    }
}

} // namespace asks
