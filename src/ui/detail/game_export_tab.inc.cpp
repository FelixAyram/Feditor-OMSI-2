// From OMSI to BeamNG.drive and Euro Truck Simulator 2 (proton_window.cpp includes this inside its own namespace). What is
// made goes in a folder of its own; before anything is made, its conditions have to be agreed to.

struct GameOut {
    fs::path base;      // where the new folder goes
    fs::path made;      // the folder of the last one
    char name[64]{};
    fs::path of;        // the map the name is of
    bool agreed = false, in_game = false, was_ets = false;
    Work<bm::Progress> bng;
    Work<et::Progress> ets;
};
GameOut& go() {
    static GameOut g;
    return g;
}
bool game_out_busy() { return go().bng.busy() || go().ets.busy(); }

// Whether a folder is inside a game's own.
bool in_a_game(const fs::path& d) {
    std::error_code ec;
    for (fs::path p = d.lexically_normal(); !p.empty(); p = p.parent_path()) {
        for (const char* f : {"Omsi.exe", "base.scs", "BeamNG.drive.exe"})
            if (fs::exists(p / f, ec)) return true;
        if (p == p.parent_path()) break;
    }
    return false;
}
void take_out_dir(const fs::path& p) {
    go().base = p, go().in_game = in_a_game(p);
}

template <class P, class F> void make_in(Work<P>& w, const fs::path& folder, F&& f) {
    w.start([folder, f = std::forward<F>(f)](P& p) {
        std::error_code ec;
        if (!fs::create_directories(folder, ec)) throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."));
        f(p);
        if (p.ok) return;
        for (const char* d : {"mod", "modelos"}) fs::remove(folder / d, ec); // (only what is left empty)
        fs::remove(folder, ec);
    });
}
void export_to_game(bool ets, const fs::path& map) {
    auto& g = go();
    std::error_code ec;
    const std::string title = path_utf8(map.filename());
    const std::string stem = pb::clean_name(g.name) + (ets ? " ETS2" : " BeamNG");
    fs::path to = g.base / fs::u8path(stem);
    for (int i = 2; fs::exists(to, ec); ++i) to = g.base / fs::u8path(stem + " " + std::to_string(i)); // (never over another)
    g.made = to, g.was_ets = ets;
    if (ets) {
        et::ExportOptions o;
        o.omsi_root = omsi_root_for_merge(), o.map_dir = map, o.mods_dir = to / "mod", o.models_dir = to / "modelos", o.papers_dir = to;
        o.name = et::clean_name(g.name), o.title = title, o.others = true;
        make_in(g.ets, to, [o](et::Progress& p) { et::run_export(o, p); });
    } else {
        bm::ExportOptions o;
        o.omsi_root = omsi_root_for_merge(), o.map_dir = map, o.out_dir = o.papers_dir = to;
        o.name = bm::clean_level_name(g.name), o.title = title, o.others = true;
        make_in(g.bng, to, [o](bm::Progress& p) { bm::run_export(o, p); });
    }
}

void show_made() {
    const auto& g = go();
    ImGui::TextColored(theme::rgb(theme::success), "%s", tr_lit("Listo: el mapa está en su carpeta."));
    ImGui::TextWrapped("%s", path_utf8(g.made).c_str());
    if (ImGui::Button(tr_lit("Abrir carpeta"))) ShellExecuteW(nullptr, L"open", g.made.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::TextWrapped("%s", g.was_ets ? tr_lit("Para jugarlo, copiá lo que hay en «mod» a la carpeta de mods del juego.") : tr_lit("Para jugarlo, copiá el .zip a la carpeta de mods del juego."));
}

// True when they were agreed to just now.
bool draw_conditions() {
    bool yes = false;
    const std::string title = std::string(tr_lit("Antes de exportar")) + "###feditor_conditions";
    const ImVec2 mid = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(mid, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.f, 0.f));
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return false;
    for (const char* c : export_papers::kConditions) ImGui::Bullet(), ImGui::TextWrapped("%s", tr_lit(c));
    ImGui::Spacing();
    ImGui::Checkbox(tr_lit("Leí las condiciones y las acepto"), &go().agreed);
    ImGui::Spacing();
    const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button(tr_lit("Cancelar"), ImVec2(w, 32.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    ImGui::BeginDisabled(!go().agreed);
    if (ImGui::Button(tr_lit("Exportar"), ImVec2(w, 32.f))) yes = true, ImGui::CloseCurrentPopup();
    ImGui::EndDisabled();
    ImGui::EndPopup();
    return yes;
}

void draw_game_out(bool busy, bool ets) {
    auto& s = st();
    auto& g = go();
    if (g.base.empty() && !out_base.empty()) take_out_dir(out_base);
    if (g.base.empty())
        if (const auto d = pb::default_bus_zip_dir(); !d.empty()) take_out_dir(d.parent_path() / tr_lit("Mapas exportados"));
    const auto map = s.from.empty() ? live_map_dir() : s.from;
    ImGui::BeginDisabled(busy);
    ImGui::SetNextItemWidth(340.f);
    if (ImGui::BeginCombo(tr_lit("Mapa de OMSI"), map.empty() ? tr_lit("Elegí un mapa") : path_utf8(map.filename()).c_str(), ImGuiComboFlags_HeightLarge)) {
        for (const auto& m : s.installed)
            if (ImGui::Selectable(path_utf8(m.filename()).c_str(), m == map)) s.from = m;
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::TextWrapped("%s", ets ? tr_lit("Lleva un mapa de OMSI a Euro Truck Simulator 2: terreno, calles, cruces y objetos con sus texturas. Las paradas van marcadas con un poste y los faroles quedan apagados. Se usa lo que está guardado.")
                                 : tr_lit("Lleva un mapa de OMSI a BeamNG.drive: terreno, calles, objetos con sus texturas, luces y semáforos. Las paradas van marcadas con un poste. Se usa lo que está guardado."));
    ImGui::TextDisabled("%s", tr_lit("Es una función nueva: puede haber cosas que no se vean bien en el juego."));
    if (map.empty()) return;
    if (g.of != map && !busy) g.of = map, std::snprintf(g.name, sizeof(g.name), "%s", pb::clean_name(path_utf8(map.filename())).c_str());
    ImGui::Spacing();
    ImGui::BeginDisabled(busy);
    ImGui::SetNextItemWidth(300.f);
    ImGui::InputText(tr_lit("Nombre del mapa nuevo"), g.name, sizeof(g.name));
    ImGui::TextDisabled("%s", tr_lit("Carpeta donde se guarda"));
    ImGui::SameLine();
    ImGui::BeginDisabled(static_cast<bool>(s.asked));
    if (ImGui::SmallButton(tr_lit("Elegir carpeta…"))) ask_for(kAskOut);
    ImGui::EndDisabled();
    ImGui::TextWrapped("%s", path_utf8(g.base).c_str());
    if (g.in_game) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Esa carpeta es la de un juego: elegí otra."));
    else ImGui::TextDisabled("%s", tr_lit("Se hace una carpeta nueva adentro. No se toca la instalación de ningún juego."));
    ImGui::Spacing();
    ImGui::BeginDisabled(g.in_game || g.base.empty() || pb::clean_name(g.name).empty());
    if (ImGui::Button(ets ? tr_lit("Exportar a Euro Truck Simulator 2") : tr_lit("Exportar a BeamNG"), ImVec2(-1.f, 32.f))) g.agreed = false, ImGui::OpenPopup("###feditor_conditions");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (draw_conditions()) export_to_game(ets, map);
    if (ets) draw_work(g.ets, true);
    else draw_work(g.bng, true);
}
