// From BeamNG.drive and Euro Truck Simulator 2 into OMSI (proton_window.cpp includes this inside its own namespace). The
// other way: game_export_tab.inc.cpp.

namespace bm = omsi::beamng_map;
namespace et = omsi::ets2;

template <class P> struct Work { // one conversion, on a thread of its own
    std::unique_ptr<P> pr;
    std::thread th;
    [[nodiscard]] bool busy() const { return pr && !pr->done; }
    template <class F> void start(F&& f) {
        if (th.joinable()) th.join();
        pr = std::make_unique<P>();
        th = std::thread([f = std::forward<F>(f), p = pr.get()] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            try {
                f(*p);
            } catch (const std::exception& e) {
                std::lock_guard<std::mutex> lk(p->mu);
                p->error = e.what();
            }
            p->done = true;
        });
    }
    ~Work() {
        if (pr) pr->cancel = true;
        if (th.joinable()) th.join();
    }
};

struct Others {
    // BeamNG
    struct Level { fs::path source; bm::LevelChoice level; };
    std::vector<Level> levels;
    std::vector<fs::path> added; // picked by hand
    std::future<std::vector<Level>> finding;
    bool looked = false, traffic = true, left = false, paint = true;
    int pick = -1, km = 0; // km: 0 all of it
    fs::path bng;
    char name[64]{};
    Work<bm::Progress> bng_work;
    // Euro Truck
    fs::path ets;
    std::vector<fs::path> mods;
    struct Maps { std::vector<et::MapInfo> maps; std::vector<std::string> notes; };
    Maps maps;
    std::future<Maps> reading;
    bool ets_looked = false, ground = true, things = true;
    int map = -1;
    float radius = 2.5f, at[2]{}; // km; the middle, in metres of the game (east, south)
    char ets_name[64]{};
    Work<et::Progress> ets_work;
};
Others& ot() {
    static Others o;
    return o;
}
bool game_out_busy();
bool others_busy() { return game_out_busy() || ot().bng_work.busy() || ot().ets_work.busy(); }

void find_levels() {
    auto& o = ot();
    if (o.finding.valid()) return;
    o.looked = true;
    o.finding = std::async(std::launch::async, [added = o.added] {
        std::vector<Others::Level> out;
        std::set<fs::path> seen;
        const auto look = [&](const fs::path& p) {
            if (!seen.insert(p).second) return;
            try {
                for (auto& l : bm::list_levels(p)) out.push_back({p, std::move(l)});
            } catch (const std::exception&) {} // (not one that opens)
        };
        for (const auto& p : added) look(p);
        int n = 0;
        if (const auto mods = bm::find_mods_dir(); !mods.empty())
            for (const auto& d : {mods, mods / "repo", mods / "unpacked"}) {
                std::error_code ec;
                for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && n < 1500; it.increment(ec), ++n) {
                    std::error_code e2;
                    if (it->path().extension() == ".zip" || (d.filename() == "unpacked" && it->is_directory(e2))) look(it->path());
                }
            }
        return out;
    });
}
void read_ets() {
    auto& o = ot();
    if (o.reading.valid()) return;
    o.ets_looked = true;
    o.reading = std::async(std::launch::async, [mods = o.mods, game = o.ets] {
        Others::Maps m;
        try {
            m.maps = et::list_maps(mods, game, &m.notes);
        } catch (const std::exception& e) {
            m.notes.emplace_back(e.what());
        }
        return m;
    });
}
void name_it(char (&to)[64], const char* game, const std::string& n) { std::snprintf(to, sizeof(to), "%s %s", game, pb::clean_name(n).c_str()); }
void pick_level(int i) {
    auto& o = ot();
    o.pick = i;
    name_it(o.name, "BeamNG", o.levels[static_cast<std::size_t>(i)].level.name);
}
void pick_ets(int i) {
    auto& o = ot();
    o.map = i;
    const auto& m = o.maps.maps[static_cast<std::size_t>(i)];
    o.at[0] = static_cast<float>(m.start_x), o.at[1] = static_cast<float>(m.start_z);
    name_it(o.ets_name, "ETS2", m.name);
}

// What the window that asks for a file brought (kAsk...)
constexpr int kAskLevel = 3, kAskLevelDir = 4, kAskEts = 5, kAskEtsDir = 6, kAskEtsGame = 7, kAskBngGame = 8, kAskOut = 9;
void take_out_dir(const fs::path& p);
void show_made();
void take_other(int what, const fs::path& p) {
    auto& o = ot();
    if (what == kAskOut) take_out_dir(p), out_base = p, keep_mods();
    else if (what == kAskBngGame) o.bng = p;
    else if (what == kAskLevel || what == kAskLevelDir) o.added.insert(o.added.begin(), p), o.pick = -1, find_levels();
    else {
        if (what == kAskEtsGame) o.ets = p;
        else if (std::find(o.mods.begin(), o.mods.end(), p) == o.mods.end()) o.mods.push_back(p);
        o.map = -1;
        read_ets();
    }
}

template <class P> void draw_work(Work<P>& w, bool out = false) {
    if (!w.pr) return;
    auto& p = *w.pr;
    std::lock_guard<std::mutex> lk(p.mu);
    ImGui::Separator();
    if (!p.done) {
        ImGui::TextWrapped("%s", p.stage.c_str());
        ImGui::ProgressBar(p.frac, ImVec2(-1.f, 0.f));
        if (ImGui::Button(tr_lit("Detener"))) p.cancel = true;
        return;
    }
    if (!p.ok) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", p.cancel ? tr_lit("Cancelado") : p.error.c_str());
        ImGui::PopStyleColor();
        return;
    }
    if (out) show_made();
    else {
        ImGui::TextColored(theme::rgb(theme::success), "%s", tr_lit("Listo: el mapa ya está en OMSI."));
        if (ImGui::Button(tr_lit("Abrir el mapa"))) request_open_map(p.out), st().open = false;
    }
    for (const auto& n : p.notes) ImGui::Bullet(), ImGui::TextWrapped("%s", n.c_str());
    const auto lost = [&](const auto& v, auto&& line) {
        if (v.empty() || !ImGui::CollapsingHeader(tr_lit("Lo que no pasó igual"))) return;
        int n = 0;
        for (const auto& l : v) {
            if (++n > 200) break;
            ImGui::Bullet(), ImGui::TextWrapped("%s", line(l).c_str());
        }
    };
    if constexpr (requires { p.lost; }) lost(p.lost, [](const bm::Lost& l) { return std::to_string(l.count) + " " + l.what + (l.name.empty() ? "" : " (" + l.name + ")") + ": " + l.why; });
    else lost(p.skipped, [](const et::Skipped& l) { return std::to_string(l.count) + " " + l.what + ": " + l.why; });
}
// The name of the map to be, and whether it can be it
bool draw_name(char (&name)[64], bool quiet) {
    ImGui::SetNextItemWidth(300.f);
    ImGui::InputText(tr_lit("Nombre del mapa nuevo"), name, sizeof(name));
    const auto why = name[0] ? map::invalid_map_folder_reason(omsi_root_for_merge(), name) : std::string();
    if (!why.empty() && !quiet) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit(why.c_str()));
    draw_map_place(false);
    ImGui::TextDisabled("%s", tr_lit("El mapa sigue siendo de su autor: para publicarlo hace falta su permiso."));
    return name[0] && why.empty();
}

// (test: FEDITOR_TEST_GAMES="beamng|<.zip or empty>|<folder>|<km>" or "ets2|<mod or empty>|<folder>|<km>|<x>|<z>": opens the
//  window there, takes the first map of the list, fills it in and starts)
std::vector<std::string> g_test;
bool test_presses(bool ready, char (&name)[64]) {
    if (!ready || g_test.size() < 4) return false;
    std::snprintf(name, sizeof(name), "%s", g_test[2].c_str());
    return true;
}

void draw_beamng_in(bool busy) {
    auto& o = ot();
    if (!o.looked) {
        std::error_code ec;
        o.bng = bng::load_prefs().install; // (the one BeamNG levels are opened with)
        if (o.bng.empty() || !fs::is_directory(o.bng, ec)) o.bng = bng::find_beamng_install();
        find_levels();
    }
    if (o.finding.valid() && o.finding.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        o.levels = o.finding.get(), o.pick = -1;
        if (!o.levels.empty() && !o.added.empty() && o.levels[0].source == o.added[0]) pick_level(0);
    }
    ImGui::TextWrapped("%s", tr_lit("Hace un mapa de OMSI con un nivel de BeamNG.drive: su terreno, sus calles y sus objetos. Los objetos que son del juego no se copian: va algo simple del mismo tamaño."));
    ImGui::Spacing();
    ImGui::BeginDisabled(busy || st().asked || o.finding.valid());
    if (ImGui::Button(tr_lit("Elegir un .zip…"))) ask_for(kAskLevel);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Agregar una carpeta…"))) ask_for(kAskLevelDir);
    ImGui::TextDisabled("%s", tr_lit("Carpeta del juego"));
    ImGui::SameLine();
    if (ImGui::SmallButton(tr_lit("Elegir carpeta…"))) ask_for(kAskBngGame);
    ImGui::TextWrapped("%s", o.bng.empty() ? tr_lit("No lo encontré: elegila con el botón.") : path_utf8(o.bng).c_str());
    ImGui::BeginChild("##levels", ImVec2(0.f, 170.f), ImGuiChildFlags_Borders);
    if (o.finding.valid()) ImGui::TextUnformatted(tr_lit("Buscando mapas…"));
    else if (o.levels.empty()) ImGui::TextWrapped("%s", tr_lit("No encontré niveles entre tus mods. Elegí el .zip de uno."));
    for (int i = 0; i < static_cast<int>(o.levels.size()); ++i) {
        const auto& l = o.levels[static_cast<std::size_t>(i)];
        ImGui::PushID(i);
        std::string t = l.level.title.empty() ? l.level.name : l.level.title;
        if (l.level.size_m > 0) {
            char b[32];
            std::snprintf(b, sizeof(b), "   (%.1f km)", l.level.size_m / 1000.f);
            t += b;
        }
        if (ImGui::Selectable(t.c_str(), o.pick == i)) pick_level(i);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_utf8(l.source).c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::SetNextItemWidth(220.f);
    ImGui::SliderInt(tr_lit("Hasta cuántos km del centro"), &o.km, 0, 8, o.km ? "%d km" : tr_lit("todo"));
    ImGui::Checkbox(tr_lit("Tráfico"), &o.traffic), ImGui::SameLine();
    ImGui::Checkbox(tr_lit("Se maneja por la izquierda"), &o.left);
    ImGui::Checkbox(tr_lit("También la pintura del suelo: líneas, manchas, bordes"), &o.paint);
    ImGui::EndDisabled();
    const bool test = test_presses(!busy && !o.finding.valid() && !o.levels.empty(), o.name);
    if (test) {
        if (o.pick < 0) o.pick = 0;
        o.km = std::atoi(g_test[3].c_str()), g_test.clear();
    }
    const bool ok = draw_name(o.name, busy || (o.bng_work.pr && o.bng_work.pr->done));
    ImGui::BeginDisabled(busy || o.pick < 0 || !ok);
    if (ImGui::Button(tr_lit("Importar de BeamNG"), ImVec2(-1.f, 32.f)) || (test && ok)) {
        const auto& l = o.levels[static_cast<std::size_t>(o.pick)];
        bm::ImportOptions q;
        q.omsi_root = omsi_root_for_merge(), q.source = l.source, q.level = l.level.name, q.beamng_dir = o.bng, q.folder = o.name;
        q.radius_m = o.km * 1000.0, q.traffic = o.traffic, q.left_hand = o.left, q.small_paint = o.paint;
        o.bng_work.start([q](bm::Progress& p) { bm::run_import(q, p); });
    }
    ImGui::EndDisabled();
    draw_work(o.bng_work);
}

void draw_ets_in(bool busy) {
    auto& o = ot();
    if (!o.ets_looked) {
        o.ets = bng::find_steam_game("Euro Truck Simulator 2", {"base_map.scs", "base.scs"});
        read_ets();
    }
    if (o.reading.valid() && o.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        o.maps = o.reading.get(), o.map = -1;
        if (o.maps.maps.size() == 1) pick_ets(0);
    }
    ImGui::TextWrapped("%s", tr_lit("Hace un mapa de OMSI con una parte de uno de Euro Truck Simulator 2: sus calles, cruces y terreno. Los modelos del juego no se copian: va algo simple del mismo tamaño."));
    ImGui::Spacing();
    ImGui::BeginDisabled(busy || st().asked || o.reading.valid());
    ImGui::TextDisabled("%s", tr_lit("Carpeta del juego"));
    ImGui::TextWrapped("%s", o.ets.empty() ? tr_lit("No lo encontré: elegila con el botón.") : path_utf8(o.ets).c_str());
    if (ImGui::Button(tr_lit("Elegir carpeta…"))) ask_for(kAskEtsGame);
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr_lit("Mods de mapas, en el orden en que los carga el juego"));
    for (std::size_t i = 0; i < o.mods.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const bool out = ImGui::SmallButton("x");
        ImGui::SameLine();
        ImGui::TextUnformatted(path_utf8(o.mods[i].filename()).c_str());
        ImGui::PopID();
        if (out) {
            o.mods.erase(o.mods.begin() + static_cast<std::ptrdiff_t>(i)), read_ets();
            break;
        }
    }
    if (ImGui::Button(tr_lit("Agregar un mod…"))) ask_for(kAskEts);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Agregar una carpeta…"))) ask_for(kAskEtsDir);
    ImGui::BeginChild("##etsmaps", ImVec2(0.f, 110.f), ImGuiChildFlags_Borders);
    if (o.reading.valid()) ImGui::TextUnformatted(tr_lit("Buscando mapas…"));
    else if (o.maps.maps.empty()) ImGui::TextWrapped("%s", tr_lit("No hay ningún mapa en esos archivos."));
    for (int i = 0; i < static_cast<int>(o.maps.maps.size()); ++i) {
        const auto& m = o.maps.maps[static_cast<std::size_t>(i)];
        ImGui::PushID(i);
        if (ImGui::Selectable(m.name.c_str(), o.map == i)) pick_ets(i);
        ImGui::PopID();
    }
    const auto shut = [&](const std::string& n) { return n.find(tr_lit("El mapa está protegido por su autor: no se abre.")) != std::string::npos || n.find(tr_lit("El archivo está dañado, cifrado o protegido: no se abre.")) != std::string::npos; };
    for (const auto& n : o.maps.notes)
        if (!shut(n)) ImGui::TextWrapped("%s", n.c_str());
    ImGui::EndChild();
    if (std::any_of(o.maps.notes.begin(), o.maps.notes.end(), shut)) { // (out of the list: in there it went by unseen)
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        for (const auto& n : o.maps.notes)
            if (shut(n)) ImGui::TextWrapped("%s", n.c_str());
        ImGui::PopStyleColor();
        ImGui::TextWrapped("%s", tr_lit("Feditor no abre ni descifra mapas protegidos. Pedile a su autor una versión sin proteger, o elegí otro de la lista."));
    }
    ImGui::SetNextItemWidth(220.f);
    ImGui::SliderFloat(tr_lit("Radio"), &o.radius, 0.5f, 10.f, "%.1f km", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(220.f);
    ImGui::InputFloat2(tr_lit("Centro: X y Z del juego"), o.at, "%.0f");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Son el primero y el último número que muestra el editor de mapas del juego abajo de la pantalla."));
    ImGui::Checkbox(tr_lit("Terreno"), &o.ground), ImGui::SameLine();
    ImGui::Checkbox(tr_lit("Cruces y objetos"), &o.things);
    ImGui::EndDisabled();
    const bool test = test_presses(!busy && !o.reading.valid() && !o.maps.maps.empty(), o.ets_name);
    if (test) {
        if (o.map < 0) pick_ets(0);
        std::snprintf(o.ets_name, sizeof(o.ets_name), "%s", g_test[2].c_str());
        o.radius = static_cast<float>(std::atof(g_test[3].c_str()));
        if (g_test.size() > 5) o.at[0] = static_cast<float>(std::atof(g_test[4].c_str())), o.at[1] = static_cast<float>(std::atof(g_test[5].c_str()));
        g_test.clear();
    }
    const bool ok = draw_name(o.ets_name, busy || (o.ets_work.pr && o.ets_work.pr->done));
    ImGui::BeginDisabled(busy || o.map < 0 || !ok);
    if (ImGui::Button(tr_lit("Importar de Euro Truck Simulator 2"), ImVec2(-1.f, 32.f)) || (test && ok)) {
        et::ImportOptions q;
        q.omsi_root = omsi_root_for_merge(), q.mods = o.mods, q.game_dir = o.ets, q.map = o.maps.maps[static_cast<std::size_t>(o.map)].name, q.folder = o.ets_name;
        q.radius_m = o.radius * 1000.0, q.center_x = o.at[0], q.center_z = o.at[1], q.terrain = o.ground, q.objects = o.things;
        o.ets_work.start([q](et::Progress& p) { et::run_import(q, p); });
    }
    ImGui::EndDisabled();
    draw_work(o.ets_work);
}
