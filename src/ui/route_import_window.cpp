// "Mapa desde una línea de colectivo": search a line (OpenStreetMap or a city's GTFS file), choose its directions and
// what to generate, and follow the generation, which goes on in the background with the editor in use.
#include "omsi/map_create.hpp"
#include "omsi/map_tile_editor.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/route_map_gen.hpp"
#include "omsi/utf8_win32.hpp"
#include "routegen/extend.hpp"
#include "ui/i18n.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <climits>
#include <cstdio>
#include <future>
#include <set>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using i18n::tr_lit;

namespace {

struct Found {
    std::vector<rg::LineVariant> lines;
    std::string error;
};
struct ImportState {
    bool open = false, focus = false;
    int source = 0; // 0 OpenStreetMap, 1 GTFS
    char city[96]{}, line[64]{};
    char folder[128]{};
    fs::path gtfs;
    std::future<Found> search;
    Found found;
    std::vector<rg::LineVariant> chosen; // the ways the map gets, of one line or several
    fs::path chosen_from;                // their GTFS file ("": OpenStreetMap)
    bool other_source = false;           // the ones chosen before came from another source and are gone
    [[nodiscard]] int chosen_at(const rg::LineVariant& v) const {
        for (std::size_t i = 0; i < chosen.size(); ++i)
            if (chosen[i].osm_id == v.osm_id && chosen[i].gtfs_shape == v.gtfs_shape) return static_cast<int>(i);
        return -1;
    }
    void choose(const rg::LineVariant& v, bool on) {
        const int at = chosen_at(v);
        if (on && at < 0) chosen.push_back(v);
        else if (!on && at >= 0) chosen.erase(chosen.begin() + at);
    }
    bool searched = false;
    rg::Options opt;
    bool whole = true;
    int tiles = 20;
    std::future<std::vector<std::string>> buses_job;
    std::vector<std::string> buses;
    bool buses_asked = false;
    char bus_filter[64]{};
    bool strip_closed = false;
    // agencies' own files (GTFS) by city
    struct Feeds {
        std::vector<rg::Feed> v;
        std::string error;
    };
    std::future<Feeds> feeds_job;
    Feeds feeds;
    bool feeds_done = false;
    std::future<std::pair<fs::path, std::string>> get_job;
    std::atomic<std::uint64_t> got{0};
    std::atomic<bool> stop_get{false};
    std::string get_name, get_error;
    ~ImportState() { stop_get = true; } // (a download under way does not hold the exit)
};
ImportState& is() {
    static ImportState s;
    return s;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

template <class T> bool ready(std::future<T>& f) {
    return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

void list_buses() {
    auto& s = is();
    if (!s.buses_asked && !omsi_root_for_merge().empty()) {
        s.buses_asked = true;
        s.buses_job = std::async(std::launch::async, [root = omsi_root_for_merge()] {
            std::vector<std::string> v;
            std::error_code ec, e2;
            for (const auto& d : fs::directory_iterator(root / "Vehicles", ec)) {
                if (!d.is_directory(e2)) continue;
                for (const auto& f : fs::directory_iterator(d.path(), e2)) {
                    const auto n = path_utf8(f.path().filename());
                    const auto l = lower(n);
                    if (l.size() > 4 && l.compare(l.size() - 4, 4, ".bus") == 0 && l.rfind("ai_", 0) != 0)
                        v.push_back("Vehicles\\" + path_utf8(d.path().filename()) + "\\" + n);
                }
            }
            std::sort(v.begin(), v.end());
            return v;
        });
    }
    if (ready(s.buses_job)) s.buses = s.buses_job.get();
}

bool bus_combo(const char* id, std::string& bus) {
    auto& s = is();
    list_buses();
    bool changed = false;
    if (ImGui::BeginCombo(id, bus.c_str(), ImGuiComboFlags_HeightLarge)) {
        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##f", tr_lit("Buscar bus…"), s.bus_filter, sizeof(s.bus_filter));
        const auto nd = lower(s.bus_filter);
        for (const auto& b : s.buses) {
            if (!nd.empty() && lower(b).find(nd) == std::string::npos) continue;
            if (ImGui::Selectable(b.c_str(), b == bus)) bus = b, changed = true;
        }
        ImGui::EndCombo();
    }
    return changed;
}

void draw_progress(const rg::Snapshot& p, bool small_box) {
    if (p.running) {
        const float f = p.tiles_total > 0 ? static_cast<float>(p.tiles_done) / static_cast<float>(p.tiles_total) : 0.f;
        char b[64];
        std::snprintf(b, sizeof(b), "%d / %d tiles", p.tiles_done, p.tiles_total);
        ImGui::ProgressBar(f, ImVec2(small_box ? 330.f : -1.f, 0.f), p.tiles_total ? b : "...");
    }
    ImGui::PushTextWrapPos(small_box ? 350.f : 0.f);
    if (p.failed) ImGui::TextColored(theme::rgb(theme::danger), "%s", p.error.c_str());
    else if (p.done) ImGui::TextColored(theme::rgb(theme::success), "%s", rg::last_was_extension() ? tr_lit("Mapa ampliado") : tr_lit("Mapa terminado"));
    else if (p.cancelled) ImGui::TextUnformatted(rg::last_was_extension() ? tr_lit("Cancelado: el mapa quedó como estaba") : tr_lit("Cancelado: queda lo que ya se generó"));
    else ImGui::TextUnformatted(p.stage.c_str());
    if (p.streets && !small_box)
        ImGui::TextDisabled(tr_lit("%.1f km · %d calles · %d cruces · %d casas · %d árboles · %d paradas · %d líneas"), p.route_km, p.streets,
                            p.crossings, p.houses, p.trees, p.stops, p.lines);
    if (!small_box)
        for (const auto& n : p.notes) ImGui::TextDisabled("- %s", n.c_str());
    ImGui::PopTextWrapPos();
    std::error_code ec;
    const bool here = !p.global_cfg.empty() && !live_map_dir().empty() && fs::equivalent(p.global_cfg.parent_path(), live_map_dir(), ec);
    bool line = false;
    if (p.openable && !here) {
        if (ImGui::Button(p.done ? tr_lit("Abrir el mapa") : tr_lit("Entrar ya al mapa"))) request_open_map(p.global_cfg);
        if (!p.done && ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("Los tiles que faltan aparecen solos a medida que se terminan."));
        line = true;
    }
    if (p.running) {
        if (line) ImGui::SameLine();
        if (ImGui::Button(tr_lit("Detener"))) rg::global_job().cancel();
    }
}

fs::path gtfs_cache() { return omsi_root_for_merge() / ".feditor" / "gtfs"; }

void draw_feeds() {
    auto& s = is();
    if (ready(s.feeds_job)) s.feeds = s.feeds_job.get(), s.feeds_done = true;
    if (ready(s.get_job)) {
        auto r = s.get_job.get();
        s.get_error = r.second;
        if (!r.first.empty()) s.gtfs = r.first, s.source = 2;
    }
    const bool busy = s.feeds_job.valid();
    ImGui::SetNextItemWidth(300.f);
    const bool enter = ImGui::InputTextWithHint("##city", tr_lit("Ciudad (ej. Buenos Aires)"), s.city, sizeof(s.city), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    ImGui::BeginDisabled(busy || s.city[0] == '\0');
    if (ImGui::Button(busy ? tr_lit("Buscando...") : tr_lit("Buscar empresas"), ImVec2(-1.f, 0.f)) || (enter && !busy && s.city[0])) {
        s.feeds = {};
        s.feeds_done = false;
        s.feeds_job = std::async(std::launch::async, [city = std::string(s.city), dir = gtfs_cache()] {
            ImportState::Feeds f;
            f.v = rg::find_feeds(city, dir, f.error);
            return f;
        });
    }
    ImGui::EndDisabled();
    if (s.feeds_done && s.feeds.v.empty()) ImGui::TextColored(theme::rgb(theme::warning), "%s", s.feeds.error.c_str());
    if (!s.feeds.v.empty()) {
        ImGui::BeginChild("##feeds", ImVec2(0.f, (std::min)(200.f, 16.f + ImGui::GetFrameHeightWithSpacing() * static_cast<float>(s.feeds.v.size()))), ImGuiChildFlags_Borders);
        for (std::size_t i = 0; i < s.feeds.v.size(); ++i) {
            const auto& f = s.feeds.v[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::BeginDisabled(s.get_job.valid());
            if (ImGui::Button(tr_lit("Usar"))) {
                s.got = 0;
                s.stop_get = false;
                s.get_error.clear();
                s.get_name = f.provider;
                s.get_job = std::async(std::launch::async, [f, dir = gtfs_cache(), &s] {
                    std::string e;
                    auto p = rg::download_feed(f, dir, e, s.got, s.stop_get);
                    return std::pair{p, e};
                });
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextUnformatted(f.provider.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s%s", f.place.c_str(), f.old ? tr_lit(" · datos viejos") : "");
            if (!f.license.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", f.license.c_str());
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
    if (s.get_job.valid()) {
        ImGui::Text(tr_lit("Bajando %s: %.1f MB"), s.get_name.c_str(), static_cast<double>(s.got.load()) / 1048576.0);
        ImGui::SameLine();
        if (ImGui::SmallButton(tr_lit("Detener"))) s.stop_get = true;
    } else if (!s.get_error.empty()) {
        ImGui::TextColored(theme::rgb(theme::warning), "%s", s.get_error.c_str());
    } else if (!s.gtfs.empty()) {
        ImGui::TextDisabled("%s %s", tr_lit("Archivo listo:"), s.get_name.empty() ? path_utf8(s.gtfs.filename()).c_str() : s.get_name.c_str());
    }
}

// Tiles beside the open map's, to be made with their real streets and joined to it: a click on each.
void draw_extend(bool busy) {
    using Key = std::pair<std::int32_t, std::int32_t>;
    static fs::path s_map;
    static fs::file_time_type s_time{};
    static double s_look = -10;
    static std::string s_why;
    static std::set<Key> s_have, s_pick;
    const auto dir = live_map_dir();
    if (dir != s_map || ImGui::GetTime() - s_look > 1.0) {
        s_look = ImGui::GetTime();
        std::error_code ec;
        const auto t = fs::last_write_time(dir / "global.cfg", ec);
        if (dir != s_map) s_pick.clear();
        if (dir != s_map || t != s_time) {
            s_have.clear();
            if (const auto g = map::load_global_map(dir / "global.cfg"))
                for (const auto& k : g->tiles) s_have.insert({k.grid_x, k.grid_y});
            std::erase_if(s_pick, [](const Key& k) { return s_have.count(k) > 0; });
        }
        s_map = dir;
        s_time = t;
        s_why = rg::extend_problem(dir);
    }
    if (!s_why.empty() || s_have.empty()) {
        ImGui::TextWrapped("%s", s_why.empty() ? tr_lit("No se pudo leer el global.cfg del mapa") : s_why.c_str());
        return;
    }
    ImGui::TextWrapped("%s", tr_lit("Hacé clic en los tiles que querés sumar al borde: se generan con sus calles y casas reales, unidos a lo que ya está. Lo que tiene el mapa no se toca."));
    const auto beside = [&](Key k) {
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (s_have.count({k.first + a, k.second + b})) return true;
        return false;
    };
    int x0 = INT_MAX, x1 = INT_MIN, y0 = INT_MAX, y1 = INT_MIN;
    for (const auto& k : s_have) x0 = (std::min)(x0, k.first), x1 = (std::max)(x1, k.first), y0 = (std::min)(y0, k.second), y1 = (std::max)(y1, k.second);
    --x0, ++x1, --y0, ++y1;
    const int nx = x1 - x0 + 1, ny = y1 - y0 + 1;
    const float cs = (std::clamp)((std::min)((ImGui::GetContentRegionAvail().x - 16.f) / static_cast<float>(nx), 280.f / static_cast<float>(ny)), 9.f, 26.f);
    ImGui::BeginChild("##ext", ImVec2(0.f, (std::min)(300.f, cs * static_cast<float>(ny) + 18.f)), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##grid", ImVec2(cs * static_cast<float>(nx), cs * static_cast<float>(ny)));
    Key over{INT_MIN, INT_MIN};
    if (ImGui::IsItemHovered()) {
        const ImVec2 m = ImGui::GetIO().MousePos;
        over = {x0 + static_cast<int>((m.x - at.x) / cs), y1 - static_cast<int>((m.y - at.y) / cs)}; // (north up)
        const bool can = !s_have.count(over) && beside(over);
        if (can && !busy && ImGui::IsItemClicked())
            if (!s_pick.erase(over)) s_pick.insert(over);
        ImGui::SetTooltip("%d, %d%s%s", over.first, over.second, can ? "" : " - ", can ? "" : s_have.count(over) ? tr_lit("ya está en el mapa") : tr_lit("no está al lado del mapa"));
    }
    auto* dl = ImGui::GetWindowDrawList();
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const Key k{x, y};
            const ImVec2 a(at.x + cs * static_cast<float>(x - x0) + 1.f, at.y + cs * static_cast<float>(y1 - y) + 1.f), b(a.x + cs - 2.f, a.y + cs - 2.f);
            if (s_have.count(k)) dl->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_TextDisabled), 2.f);
            else if (s_pick.count(k)) dl->AddRectFilled(a, b, ImGui::GetColorU32(theme::rgb(theme::success)), 2.f);
            else if (beside(k)) dl->AddRect(a, b, ImGui::GetColorU32(k == over ? ImGuiCol_Text : ImGuiCol_Border), 2.f);
        }
    ImGui::EndChild();
    ImGui::TextDisabled("%s", tr_lit("Guardá el mapa antes: las calles nuevas se unen a lo que está guardado."));
    char b[80];
    std::snprintf(b, sizeof(b), tr_lit("Ampliar el mapa (%d tiles)"), static_cast<int>(s_pick.size()));
    ImGui::BeginDisabled(busy || s_pick.empty());
    if (ImGui::Button(b, ImVec2(-1.f, 30.f))) {
        rg::ExtendRequest q;
        q.omsi_root = omsi_root_for_merge();
        q.map_dir = dir;
        q.tiles.assign(s_pick.begin(), s_pick.end());
        is().strip_closed = false;
        if (rg::start_extension(rg::global_job(), std::move(q))) s_pick.clear();
    }
    ImGui::EndDisabled();
}

void draw_window() {
    auto& s = is();
    if (ready(s.search)) {
        s.found = s.search.get();
        if (!s.found.lines.empty()) {
            const fs::path from = s.source ? s.gtfs : fs::path{};
            s.other_source = !s.chosen.empty() && from != s.chosen_from;
            if (from != s.chosen_from) s.chosen.clear();
            s.chosen_from = from;
        }
        for (std::size_t i = 0; i < s.found.lines.size() && i < 2; ++i) s.choose(s.found.lines[i], true); // there and back
        s.searched = true;
        if (!s.found.lines.empty() && !s.folder[0]) { // a name for the map, to change if wanted
            std::string n = "Linea " + std::string(s.line), base = n;
            for (int k = 2; fs::exists(omsi_root_for_merge() / "maps" / omsi::utf8_to_wide(n)) && k < 50; ++k) n = base + " (" + std::to_string(k) + ")";
            std::snprintf(s.folder, sizeof(s.folder), "%s", n.c_str());
        }
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(680.f, (std::min)(780.f, vp->Size.y - 40.f)), ImGuiCond_Appearing);
    if (s.focus) ImGui::SetNextWindowFocus(), s.focus = false;
    if (!ImGui::Begin((std::string(tr_lit("Mapa desde una línea de colectivo")) + "###feditor_route").c_str(), &s.open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) s.open = false;
    const auto p = rg::global_job().snapshot();
    if (p.running || p.done || p.failed || p.cancelled) {
        draw_progress(p, false);
        ImGui::Separator();
    }
    if (!live_map_dir().empty() && ImGui::CollapsingHeader(tr_lit("Ampliar el mapa abierto"))) draw_extend(p.running);
    ImGui::BeginDisabled(p.running);
    ImGui::SeparatorText(tr_lit("1. La línea"));
    ImGui::RadioButton(tr_lit("OpenStreetMap"), &s.source, 0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Las líneas que dibujó la comunidad, en cualquier ciudad del mundo."));
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("Empresas de transporte (como Google Maps)"), &s.source, 2);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr_lit("Los recorridos y paradas oficiales (GTFS) que cada empresa le entrega a Google Maps, de miles de ciudades."));
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("Archivo GTFS (.zip)"), &s.source, 1);
    if (s.source == 2) draw_feeds();
    if (s.source == 0) {
        ImGui::SetNextItemWidth(300.f);
        ImGui::InputTextWithHint("##city", tr_lit("Ciudad (ej. Buenos Aires)"), s.city, sizeof(s.city));
        ImGui::SameLine();
    } else if (s.source == 1) {
        if (ImGui::Button(s.gtfs.empty() ? tr_lit("Elegir archivo...") : path_utf8(s.gtfs.filename()).c_str(), ImVec2(300.f, 0.f))) {
            wchar_t file[MAX_PATH]{};
            OPENFILENAMEW o{};
            o.lStructSize = sizeof(o);
            o.hwndOwner = GetActiveWindow();
            o.lpstrFilter = L"GTFS (*.zip)\0*.zip\0";
            o.lpstrFile = file;
            o.nMaxFile = MAX_PATH;
            o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&o)) s.gtfs = file;
        }
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(140.f);
    const bool enter = ImGui::InputTextWithHint("##line", tr_lit("Línea (ej. 59)"), s.line, sizeof(s.line), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool busy = s.search.valid();
    ImGui::BeginDisabled(busy || s.line[0] == '\0' || (s.source != 0 && s.gtfs.empty()));
    if (ImGui::Button(busy ? tr_lit("Buscando...") : tr_lit("Buscar"), ImVec2(-1.f, 0.f)) || (enter && !busy && s.line[0] && (s.source == 0 || !s.gtfs.empty()))) {
        s.found = {};
        s.searched = false;
        s.search = std::async(std::launch::async, [src = s.source, city = std::string(s.city), line = std::string(s.line), zip = s.gtfs] {
            Found f;
            f.lines = src ? rg::search_gtfs(zip, line, f.error) : rg::search_lines(city, line, f.error);
            return f;
        });
    }
    ImGui::EndDisabled();
    if (s.searched && s.found.lines.empty())
        ImGui::TextColored(theme::rgb(theme::warning), "%s", s.found.error.empty() ? tr_lit("No encontré esa línea") : s.found.error.c_str());
    if (!s.found.lines.empty()) {
        const float h = (std::min)(180.f, 16.f + ImGui::GetFrameHeightWithSpacing() * static_cast<float>(s.found.lines.size()));
        ImGui::BeginChild("##dirs", ImVec2(0.f, h), ImGuiChildFlags_Borders);
        for (std::size_t i = 0; i < s.found.lines.size(); ++i) {
            const auto& l = s.found.lines[i];
            bool on = s.chosen_at(l) >= 0;
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Checkbox((l.name.empty() ? l.ref + ": " + l.from + " - " + l.to : l.name).c_str(), &on)) s.choose(l, on);
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::TextDisabled("%s", tr_lit("Marcá la ida y la vuelta de un mismo ramal."));
    }
    if (!s.chosen.empty()) {
        ImGui::Text(tr_lit("El mapa lleva %d recorridos:"), static_cast<int>(s.chosen.size()));
        int gone = -1;
        for (std::size_t i = 0; i < s.chosen.size(); ++i) {
            const auto& l = s.chosen[i];
            ImGui::PushID(1000 + static_cast<int>(i));
            if (ImGui::SmallButton("x")) gone = static_cast<int>(i);
            ImGui::SameLine();
            ImGui::TextUnformatted((l.name.empty() ? l.ref + ": " + l.from + " - " + l.to : l.name).c_str());
            ImGui::PopID();
        }
        if (gone >= 0) s.chosen.erase(s.chosen.begin() + gone);
        ImGui::TextDisabled("%s", tr_lit("Para sumar otra línea, buscala arriba: las ya elegidas quedan. Se pueden manejar todas."));
    }
    if (s.other_source) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Las líneas de un mapa salen todas de la misma fuente: saqué las que venían de otra."));
    ImGui::SeparatorText(tr_lit("2. El mapa"));
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##folder", tr_lit("Carpeta del mapa (ej. Linea 59)"), s.folder, sizeof(s.folder));
    ImGui::Checkbox(tr_lit("Recorrido completo"), &s.whole);
    if (!s.whole) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(220.f);
        ImGui::SliderInt("##tiles", &s.tiles, 4, 150, tr_lit("solo los primeros %d tiles"));
    }
    auto& o = s.opt;
    ImGui::Checkbox(tr_lit("Sólo las calles del recorrido"), &o.only_route);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr_lit("Las que cruzan salen sólo con sus primeros metros. El mapa se genera más rápido y anda con más fps."));
    if (!o.only_route) {
        ImGui::SetNextItemWidth(330.f);
        ImGui::SliderFloat("##corridor", &o.corridor_m, 60.f, 500.f, tr_lit("calles hasta a %.0f m del recorrido"));
    }
    if (ImGui::BeginTable("##what", 2)) {
        auto box = [](const char* t, bool* v, const char* tip = nullptr) {
            ImGui::TableNextColumn();
            ImGui::Checkbox(t, v);
            if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        };
        box(tr_lit("Edificios"), &o.buildings);
        box(tr_lit("Completar casas donde faltan"), &o.fill_houses, tr_lit("Donde nadie dibujó los edificios, pone casas sobre las calles según la foto satelital."));
        box(tr_lit("Árboles"), &o.trees);
        box(tr_lit("Faroles"), &o.lamps);
        box(tr_lit("Semáforos"), &o.signals);
        box(tr_lit("Autos estacionados junto al cordón"), &o.parked);
        box(tr_lit("Guardar la foto satelital"), &o.aerials);
        box(tr_lit("Cruces según la foto aérea"), &o.aerial_crossings, tr_lit("Las esquinas toman el radio que se ve en la foto. Las calles que se unen y los giros salen de OpenStreetMap."));
        box(tr_lit("Otras líneas que pasan cerca"), &o.nearby_lines, tr_lit("Suma como tránsito las líneas que comparten estas calles, con sus paradas."));
        ImGui::EndTable();
    }
    if (o.aerials) {
        // where the photo comes from
        const map::SatelliteProvider from[] = {map::SatelliteProvider::EsriWorldImagery, map::SatelliteProvider::GoogleMtSatellite};
        ImGui::SetNextItemWidth(330.f);
        const auto called = [](map::SatelliteProvider p) {
            return p == map::SatelliteProvider::GoogleMtSatellite ? tr_lit("Google Maps / Google Earth (no oficial)") : "Esri World Imagery";
        };
        if (ImGui::BeginCombo(tr_lit("Foto"), called(o.satellite))) {
            for (const auto p : from)
                if (ImGui::Selectable(called(p), p == o.satellite)) o.satellite = p;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110.f);
        char px[24];
        std::snprintf(px, sizeof(px), "%d px", o.aerial_px);
        if (ImGui::BeginCombo("##px", px)) {
            for (const int n : {1024, 2048, 4096, 8192}) {
                std::snprintf(px, sizeof(px), "%d px", n);
                if (ImGui::Selectable(px, n == o.aerial_px)) o.aerial_px = n;
            }
            ImGui::EndCombo();
        }
        if (o.satellite == map::SatelliteProvider::GoogleMtSatellite)
            ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Acceso no oficial: los términos de Google no lo permiten. Usalo bajo tu responsabilidad."));
        if (o.aerial_px > 2048) ImGui::TextDisabled("%s", tr_lit("Más de 2048 px tarda mucho más y ocupa varios GB en líneas largas."));
    }
    ImGui::SeparatorText(tr_lit("3. El servicio"));
    ImGui::SetNextItemWidth(-60.f);
    bus_combo("Bus", o.bus);
    ImGui::SetNextItemWidth(200.f);
    ImGui::SliderInt("##hw", &o.headway_min, 3, 60, tr_lit("un bus cada %d min"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(200.f);
    ImGui::DragIntRange2("##hours", &o.first_hour, &o.last_hour, 0.1f, 0, 24, "%d h", "%d h");
    const auto why = map::invalid_map_folder_reason(omsi_root_for_merge(), s.folder);
    const bool any = !s.chosen.empty();
    if (!why.empty() && s.folder[0]) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit(why.c_str()));
    ImGui::Spacing();
    ImGui::BeginDisabled(!any || !why.empty());
    if (ImGui::Button(tr_lit("Generar en segundo plano"), ImVec2(-1.f, 34.f))) {
        rg::Options go = o;
        go.omsi_root = omsi_root_for_merge();
        go.folder = go.friendly = s.folder;
        go.lines = s.chosen;
        go.gtfs_zip = s.chosen_from;
        go.max_tiles = s.whole ? 0 : s.tiles;
        if (go.last_hour <= go.first_hour) go.last_hour = go.first_hour + 1;
        s.strip_closed = false;
        rg::global_job().start(go);
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::TextDisabled("%s", tr_lit("Datos: © OpenStreetMap contributors (ODbL) · alturas: Terrain Tiles (AWS) · foto: Esri"));
    if (!live_map_dir().empty() && ImGui::CollapsingHeader(tr_lit("Cambiar el bus de las líneas del mapa abierto"))) {
        static std::string s_bus = "Vehicles\\MAN_NL_NG\\MAN_EN92_main.bus";
        ImGui::SetNextItemWidth(-120.f);
        bus_combo("##openbus", s_bus);
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Aplicar"), ImVec2(-1.f, 0.f))) request_set_bus(s_bus);
    }
    ImGui::End();
}

} // namespace

void open_route_import() {
    is().open = true;
    is().focus = true;
}

void draw_route_import() {
    auto& s = is();
    if (s.open) {
        draw_window();
        return;
    }
    const auto p = rg::global_job().snapshot();
    if ((!p.running && !p.done && !p.failed) || s.strip_closed) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y - 46.f), ImGuiCond_Appearing, ImVec2(0.5f, 1.f));
    bool keep = true;
    if (ImGui::Begin((std::string(rg::last_was_extension() ? tr_lit("Ampliando el mapa") : tr_lit("Generando el mapa de la línea")) + "###feditor_route_strip").c_str(), &keep,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing))
        draw_progress(p, true);
    ImGui::End();
    if (!keep) s.strip_closed = true;
}

} // namespace omsi::ui::map_hub
