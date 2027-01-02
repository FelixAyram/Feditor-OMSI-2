// "Mapa desde una línea de colectivo", in four steps: the country, the line (by its number or any word of its name, its
// company or its ends: no city to type), what to generate, and the map's name, photo, heights and service. The generation
// goes on in the background with the editor in use.
#include "omsi/gen_speed.hpp"
#include "omsi/geo_providers.hpp"
#include "ui/house_options.hpp"
#include "omsi/map_create.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_tile_editor.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/map_update.hpp"
#include "omsi/route_map_gen.hpp"
#include "omsi/time_left.hpp"
#include "omsi/utf8_win32.hpp"
#include "routegen/extend.hpp"
#include "routegen/netex_import.hpp"
#include "routegen/line_index.hpp"
#include "routegen/old_lines.hpp"
#include "routegen/osm_data.hpp"
#include "routegen/place_data.hpp"
#include "ui/i18n.hpp"
#include "ui/map_hub.hpp"
#include "ui/news_window.hpp"
#include "ui/own_line_window.hpp"
#include "ui/object_list_window.hpp"
#include "ui/texture_options.hpp"
#include "routegen/zone.hpp"
#include "routegen/resume.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <utility>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using i18n::tr_lit;

namespace {

struct ImportState {
    bool open = false, focus = false;
    int step = 0, go_to = -1;
    int source = 0;         // 0 the lines of a country, 1 those of a GTFS file of one's own
    std::string cc, home;   // the country, "AR"; the one Windows is set to
    char land[48]{};        // part of a country's name, to find it
    char line[64]{};        // what is looked for
    char link[160]{};       // a relation of OpenStreetMap: it says which line of which country
    std::string zone;       // only the lines there ("" all)
    bool type_here = false; // the keyboard goes to the step's box
    fs::path gtfs;
    rg::LineFinder finder;
    std::shared_ptr<const rg::LineFinder::View> view = std::make_shared<rg::LineFinder::View>();
    std::string finding, asked; // what the finder was told last (see tell_finder)
    // A line ticked: its ways come out of its company's file, which is fetched the first time.
    struct Take {
        rg::LineHit hit;
        std::string cc;
        std::shared_ptr<rg::Sweep> sweep = std::make_shared<rg::Sweep>();
        std::future<std::vector<rg::LineVariant>> job;
        std::vector<rg::LineVariant> got;
        std::string error;
        int state = 0; // 0 waiting, 1 fetching, 2 here, 3 could not be had
        bool dropped = false;
    };
    std::vector<std::shared_ptr<Take>> takes;
    std::string open_id; // the line whose ways are shown one by one
    struct Linked {
        rg::LineVariant line;
        std::string error;
    };
    std::future<Linked> link_job;
    std::future<rg::NetexPreview> netex_job; // a NeTEx file on its way to be a GTFS one
    std::string netex_said;
    std::string link_said; // what came of it
    struct Old { // «Líneas de otros años»
        char city[64]{}, line[64]{};
        int year = 2014;
        std::shared_ptr<rg::OldSweep> sweep;
        std::future<void> job;
        std::vector<rg::OldLine> lines; // as in the sweep, to be drawn without waiting
        std::string now, error;
        std::vector<std::string> silent;
        int seen = -1;
        std::map<std::string, std::vector<rg::LineVariant>> got; // of each line ticked, what the map takes
        std::string taking;
        std::future<std::pair<std::vector<rg::LineVariant>, std::string>> take;
    } old;
    char folder[128]{};
    char hk_api_key[512]{};
    bool far_away = false; // the last one ticked is in another city than those chosen before
    std::vector<rg::LineVariant> chosen; // the ways the map gets, of one line or several
    [[nodiscard]] int chosen_at(const rg::LineVariant& v) const {
        for (std::size_t i = 0; i < chosen.size(); ++i)
            if (rg::same_way(chosen[i], v)) return static_cast<int>(i);
        return -1;
    }
    void choose(const rg::LineVariant& v, bool on) {
        const int at = chosen_at(v);
        if (on && at < 0) {
            const auto placed = [](const rg::LineVariant& l) { return l.lat != 0 || l.lon != 0; };
            far_away = placed(v) && std::any_of(chosen.begin(), chosen.end(), [&](const rg::LineVariant& c) { // (one map for two cities would be all the land between them)
                return placed(c) && std::hypot((c.lat - v.lat) * 111.2, (c.lon - v.lon) * 111.2 * std::cos(v.lat * 0.0174533)) > 150.0;
            });
            if (!far_away) chosen.push_back(v);
        } else if (!on && at >= 0) {
            far_away = false;
            chosen.erase(chosen.begin() + at);
        }
    }
    rg::Options opt;
    bool whole = true;
    int tiles = 20;
    std::future<std::vector<std::string>> buses_job;
    std::vector<std::string> buses;
    bool buses_asked = false;
    char bus_filter[64]{};
    bool strip_closed = false;
    ~ImportState() {
        SecureZeroMemory(hk_api_key, sizeof(hk_api_key));
        finder.stop(); // (first: what follows may wait for a thread)
        for (auto& t : takes) t->sweep->stop = true;
        if (old.sweep) old.sweep->stop = true;
    } // (a download under way does not hold the exit)
};
ImportState& is() {
    static ImportState s;
    return s;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// "La Boca → Liniers"
std::string ends_of(const rg::LineVariant& l) {
    if (!l.from.empty() && !l.to.empty()) return l.from + " → " + l.to;
    if (!l.to.empty()) return "→ " + l.to;
    if (!l.from.empty()) return l.from + " →";
    return l.name;
}

// From where to where, with what its sign says where that is not just the last stop ("Ramal 4 - Est. Adrogue").
std::string sign_of(const rg::LineVariant& l) {
    const auto k = l.osm_id ? std::string::npos : l.name.find(" -> ");
    if (k == std::string::npos || k + 4 >= l.name.size()) return ends_of(l);
    const std::string sign = l.name.substr(k + 4);
    if (l.from.empty() || l.to.empty()) return sign;
    return rg::plain_text(l.to).find(rg::plain_text(sign)) != std::string::npos ? ends_of(l) : sign + "  ·  " + ends_of(l);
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

// The spare for when OpenStreetMap does not answer: the region's file, with what it takes up said before it is fetched.
void draw_region() {
    const auto o = rg::region_offer();
    if (o.name.empty()) return;
    const auto mb = [](std::uint64_t b) { return static_cast<int>((b + (1u << 19)) >> 20); };
    ImGui::PushID("region");
    ImGui::Separator();
    ImGui::PushTextWrapPos(0.f);
    if (o.busy) {
        char b[64];
        std::snprintf(b, sizeof(b), "%d / %d MB", mb(o.got), mb(o.bytes));
        ImGui::Text(tr_lit("Bajando el respaldo de calles: %s"), o.name.c_str());
        ImGui::ProgressBar(o.bytes ? static_cast<float>(static_cast<double>(o.got) / static_cast<double>(o.bytes)) : 0.f, ImVec2(300.f, 0.f), b);
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Detener"))) rg::stop_region();
    } else if (o.kept) {
        ImGui::TextDisabled(tr_lit("Respaldo de calles guardado: %s, %d MB, del %s."), o.name.c_str(), mb(o.bytes), o.day.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton(tr_lit("Bajar de nuevo"))) rg::download_region();
    } else {
        ImGui::TextUnformatted(tr_lit("Respaldo por si OpenStreetMap no responde: las calles de toda la región quedan en tu PC y Feditor genera desde ahí. Se baja una sola vez."));
        char b[200];
        std::snprintf(b, sizeof(b), tr_lit("Bajar %s (%d MB)"), o.name.c_str(), mb(o.bytes));
        if (ImGui::Button(b)) rg::download_region();
    }
    if (!o.error.empty()) ImGui::TextColored(theme::rgb(theme::danger), "%s", o.error.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopID();
}

void draw_progress(const rg::Snapshot& p, bool small_box) {
    if (p.running) {
        const float f = p.tiles_total > 0 ? static_cast<float>(p.tiles_done) / static_cast<float>(p.tiles_total) : 0.f;
        char b[64];
        std::snprintf(b, sizeof(b), "%d / %d tiles", p.tiles_done, p.tiles_total);
        ImGui::ProgressBar(f, ImVec2(small_box ? 330.f : -1.f, 0.f), p.tiles_total ? b : "...");
        static omsi::TimeLeft s_left;
        if (const double left = s_left.tell(p.tiles_done, p.tiles_total, ImGui::GetTime()); left > 90) ImGui::TextDisabled(tr_lit("Faltan unos %d minutos"), static_cast<int>(std::lround(left / 60)));
        else if (left > 0) ImGui::TextUnformatted(tr_lit("Falta alrededor de un minuto"));
        else if (const double said = omsi::gen_speed::left(); said > 0) ImGui::TextDisabled(tr_lit("Faltan unos %s"), omsi::gen_speed::span(said).c_str()); // (what was said before it began)
        else if (p.tiles_total > 0 && p.tiles_done < p.tiles_total) ImGui::TextDisabled("%s", tr_lit("El tiempo que falta se sabe cuando hay algunos tiles hechos"));
    }
    if (p.hk_import_total > 0) {
        char b[192];
        std::snprintf(b, sizeof(b), tr_lit("Edificios 3D de Hong Kong: %d%% - %s"),
                      static_cast<int>(p.hk_import_progress * 100.f), p.hk_import_stage.c_str());
        ImGui::ProgressBar(p.hk_import_progress, ImVec2(small_box ? 330.f : -1.f, 0.f), b);
    }
    ImGui::PushTextWrapPos(small_box ? 350.f : 0.f);
    if (p.failed) ImGui::TextColored(theme::rgb(theme::danger), "%s", p.error.c_str());
    else if (p.done) ImGui::TextColored(theme::rgb(theme::success), "%s", rg::last_was_update() ? tr_lit("Mapa actualizado") : rg::last_was_zone() ? tr_lit("Zona lista") : rg::last_was_extension() ? tr_lit("Mapa ampliado") : tr_lit("Mapa terminado"));
    else if (p.cancelled) ImGui::TextUnformatted(rg::last_was_extension() || rg::last_was_zone() || rg::last_was_update() ? tr_lit("Cancelado: el mapa quedó como estaba") : tr_lit("Cancelado: queda lo que ya se generó"));
    else ImGui::TextUnformatted(p.stage.c_str());
    if (p.streets && !small_box)
        ImGui::TextDisabled(tr_lit("%.1f km · %d calles · %d cruces · %d casas · %d árboles · %d paradas · %d líneas"), p.route_km, p.streets,
                            p.crossings, p.houses, p.trees, p.stops, p.lines);
    if (!small_box)
        for (const auto& n : p.notes) ImGui::TextDisabled("- %s", n.c_str());
    ImGui::PopTextWrapPos();
    if (!small_box) draw_region();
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
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", rg::last_was_update() ? tr_lit("Corta la actualización: el mapa queda como estaba.") : tr_lit("Corta la generación. Lo que ya está hecho queda en el disco."));
    }
}

fs::path gtfs_cache() { return omsi_root_for_merge() / ".feditor" / "gtfs"; }

// A map generated up to 1.29 whose timetables name the wrong tiles: says so, and puts it right on a click. The map is
// read on a thread of its own, once and again each time its global.cfg changes.
void draw_tile_repair(const fs::path& dir, fs::file_time_type time, bool busy) {
    struct Fixed {
        std::string error;
        int n = 0;
    };
    static fs::path s_of, s_reading;
    static fs::file_time_type s_time{};
    static std::future<int> s_look;
    static std::future<Fixed> s_fix;
    static int s_wrong = 0;
    static std::string s_error;
    const auto ready = [](const auto& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    if (ready(s_look)) {
        const int n = s_look.get();
        if (s_reading == s_of) s_wrong = n;
    }
    if (ready(s_fix)) {
        const auto r = s_fix.get();
        s_error = r.error;
        if (r.error.empty()) s_wrong = 0;
        if (r.n > 0 && s_reading == dir) request_reload_map();
    }
    if (!s_look.valid() && !s_fix.valid() && !busy && (dir != s_of || time != s_time)) {
        if (dir != s_of) s_error.clear();
        s_of = s_reading = dir;
        s_time = time;
        s_wrong = 0;
        s_look = std::async(std::launch::async, [dir] { return rg::wrong_tile_numbers(dir); });
    }
    if (dir != s_of) return;
    if (s_fix.valid()) {
        ImGui::TextUnformatted(tr_lit("Corrigiendo los horarios..."));
        return;
    }
    if (!s_error.empty()) ImGui::TextColored(theme::rgb(theme::warning), "%s", s_error.c_str());
    if (s_wrong <= 0) return;
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
    ImGui::TextWrapped(tr_lit("Este mapa tiene %d errores de una versión anterior: tramos y paradas que nombran mal su tile (el tráfico con horario no encuentra su carril) o paradas donde nunca sube nadie."), s_wrong);
    ImGui::PopStyleColor();
    ImGui::BeginDisabled(busy);
    if (ImGui::Button(tr_lit("Corregir horarios y paradas"), ImVec2(-1.f, 30.f))) ImGui::OpenPopup("##fix_tiles");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("##fix_tiles", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr_lit("¿Corregir los horarios y paradas de este mapa?"));
        ImGui::TextDisabled("%s", tr_lit("Antes se guarda un punto de restauración, y sólo cambian esos números.\nLos cambios sin guardar del editor se pierden y el mapa se recarga: guardalo antes."));
        if (ImGui::Button(tr_lit("Sí, corregir"))) {
            s_error.clear();
            s_reading = dir;
            s_fix = std::async(std::launch::async, [dir] {
                Fixed r;
                r.error = rg::repair_tile_numbers(dir, &r.n);
                return r;
            });
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cancelar"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::Separator();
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
    draw_tile_repair(dir, s_time, busy);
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
        // (held down it goes on over the others, marking or unmarking as the first one did)
        static bool s_mark = true;
        if (can && !busy && ImGui::IsItemClicked()) s_mark = !s_pick.count(over);
        if (can && !busy && ImGui::IsItemActive()) {
            if (s_mark) s_pick.insert(over);
            else s_pick.erase(over);
        }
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
    ImGui::BeginDisabled(busy);
    if (ImGui::SmallButton(tr_lit("Todos"))) // the whole ring round the map
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if (const Key k{x, y}; !s_have.count(k) && beside(k)) s_pick.insert(k);
    ImGui::SameLine();
    if (ImGui::SmallButton(tr_lit("Ninguno"))) s_pick.clear();
    ImGui::EndDisabled();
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

// The folder is that of a map made here: it is updated, not made a second time.
bool is_update(const rg::Options& o) {
    std::error_code ec;
    return !o.folder.empty() && fs::exists(o.omsi_root / "maps" / fs::u8path(o.folder) / "feditor_recorrido.txt", ec);
}
// An old line somebody dug out for the editor: once its map is made, how to support it is said again.
bool s_thanks = false;
void start_job(rg::Options go) {
    auto& state = is();
    if (go.buildings && go.hk_3d_buildings && go.hk_3d_auto_prepare) go.hk_3d_api_key = state.hk_api_key;
    SecureZeroMemory(state.hk_api_key, sizeof(state.hk_api_key));
    is().strip_closed = false;
    s_thanks = std::any_of(go.lines.begin(), go.lines.end(), [](const auto& l) { const auto f = l.gtfs_zip.filename(); return f == L"viareggio_2005.zip" || f == L"lucca_2005.zip"; });
    if (!is_update(go)) {
        rg::global_job().start(go);
        if (!go.hk_3d_api_key.empty()) SecureZeroMemory(go.hk_3d_api_key.data(), go.hk_3d_api_key.size());
        return;
    }
    omsi::gen_speed::ended(false); // (an update keeps most of the map: what was said is of a whole one)
    if (rg::Options was; go.edits.empty()) (void)rg::made_with(go.omsi_root / "maps" / fs::u8path(go.folder), was), go.edits = was.edits; // (what its preview changed holds)
    go.friendly.clear(); // (the name it has)
    (void)rg::start_update(rg::global_job(), std::move(go));
}

// The open map made again with the generator as it is now.
void draw_update(bool busy) {
    static fs::path s_map;
    static double s_look = -10;
    static std::string s_why;
    static bool s_known = false;
    static rg::Options s_how;
    const auto dir = live_map_dir();
    if (dir != s_map || ImGui::GetTime() - s_look > 2.0) {
        s_look = ImGui::GetTime();
        s_map = dir;
        s_why = rg::update_problem(dir);
        s_how = {};
        s_known = s_why.empty() && rg::made_with(dir, s_how);
    }
    if (!s_why.empty()) {
        ImGui::TextWrapped("%s", s_why.c_str());
        return;
    }
    ImGui::TextWrapped("%s", tr_lit("Lo hace de nuevo con las mejoras de esta versión, sin otra carpeta. Los cruces que no cambiaron no se calculan otra vez."));
    ImGui::TextWrapped("%s", tr_lit("Quedan los objetos y calles que agregaste, moviste o borraste, el terreno y tus tiles. Los horarios se escriben de nuevo. La versión de ahora queda guardada en «Puntos de restauración»."));
    if (!s_known) {
        ImGui::TextWrapped("%s", tr_lit("Este mapa es de antes de la 1.42 y no anotó sus líneas: elegí el país y la línea acá, y en el último paso poné el nombre de carpeta de este mapa."));
        return;
    }
    std::string lines;
    for (const auto& l : s_how.lines)
        if (const auto& r = l.ref.empty() ? l.name : l.ref; (", " + lines + ", ").find(", " + r + ", ") == std::string::npos) lines += (lines.empty() ? "" : ", ") + r;
    ImGui::BeginDisabled(busy);
    if (ImGui::Button((std::string(tr_lit("Actualizar este mapa")) + ": " + lines + "###doupdate").c_str(), ImVec2(-1.f, 30.f))) {
        is().strip_closed = false;
        (void)rg::start_update(rg::global_job(), s_how);
    }
    ImGui::EndDisabled();
}

// The agencies' files fetched so far: the lines of a city come from them too when the map is not made out of one.
std::vector<fs::path> files_here() {
    std::vector<fs::path> v;
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(gtfs_cache(), ec))
        if (f.path().extension() == ".zip" && v.size() < 6) v.push_back(f.path());
    std::sort(v.begin(), v.end());
    return v;
}

// "Linea 27", or "Linea 27 (2)" where there is one already.
std::string free_folder(std::string line) {
    for (char& c : line)
        if (std::strchr("<>:\"/\\|?*", c)) c = ' ';
    std::string n = "Linea " + line, base = n;
    for (int k = 2; fs::exists(omsi_root_for_merge() / "maps" / omsi::utf8_to_wide(n)) && k < 50; ++k) n = base + " (" + std::to_string(k) + ")";
    return n;
}

// ---- the window, a screen for each step ----

const char* const kSteps[4] = {"1. País", "2. Línea", "3. Qué generar", "4. Mapa y servicio"}; // (through tr_lit below)

// What a control does, on hover (also when it cannot be used now).
void tip(const char* t) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
    if (!ImGui::BeginTooltip()) return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 27.f);
    ImGui::TextUnformatted(t);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void say(const char* t, const ImVec4& col) {
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(t);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}
void say_dim(const char* t) { say(t, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); }

// As much of the text as fits.
std::string fit(const std::string& t, float w) {
    if (ImGui::CalcTextSize(t.c_str(), t.c_str() + t.size()).x <= w) return t;
    std::size_t lo = 0, hi = t.size();
    const float room = w - ImGui::CalcTextSize("...").x;
    while (lo + 1 < hi) {
        const std::size_t m = (lo + hi) / 2;
        (ImGui::CalcTextSize(t.c_str(), t.c_str() + m).x <= room ? lo : hi) = m;
    }
    while (lo > 0 && (static_cast<unsigned char>(t[lo]) & 0xC0) == 0x80) --lo;
    return t.substr(0, lo) + "...";
}

// Every country, by its name in the editor's language (made on a worker: Windows' own names take a while).
struct Land {
    std::string cc, name, plain;
};
const std::vector<Land>& lands() {
    static std::vector<Land> s_all;
    static std::string s_lang;
    static std::future<std::vector<Land>> s_job;
    if (ready(s_job)) s_all = s_job.get();
    if (s_lang != i18n::language_code() && !s_job.valid()) {
        s_lang = i18n::language_code();
        s_job = std::async(std::launch::async, [] {
            std::vector<Land> v;
            for (const auto& c : rg::country_codes()) {
                Land l{c, rg::country_name(c), {}};
                l.plain = rg::plain_text(l.name);
                v.push_back(std::move(l));
            }
            std::sort(v.begin(), v.end(), [](const Land& a, const Land& b) { return a.plain < b.plain; });
            return v;
        });
    }
    return s_all;
}

bool pending() { // a line ticked whose ways are not here yet
    const auto& t = is().takes;
    return std::any_of(t.begin(), t.end(), [](const auto& k) { return !k->dropped && k->state < 2; });
}

// What a step lacks to go on ("" nothing).
std::string missing(int step) {
    const auto& s = is();
    if (step == 0) {
        if (s.source == 1 && s.gtfs.empty()) return tr_lit("Falta elegir el archivo GTFS (.zip).");
        if (s.source == 0 && s.cc.empty()) return tr_lit("Falta elegir el país.");
    }
    if (step == 1 && s.chosen.empty()) return pending() ? tr_lit("Esperá: estoy bajando los datos oficiales de la línea.") : tr_lit("Falta marcar al menos una línea.");
    if (step == 3) {
        if (pending()) return tr_lit("Esperá: estoy bajando los datos oficiales de la línea.");
        if (rg::global_job().snapshot().running) return tr_lit("Ya se está generando un mapa: esperá a que termine o detenelo.");
        if (const auto dir = omsi_root_for_merge() / "maps" / fs::u8path(s.folder); s.folder[0]) { // (one made here: it is updated)
            std::error_code ec;
            if (fs::exists(dir / "feditor_recorrido.txt", ec)) return rg::update_problem(dir);
        }
        if (const auto why = map::invalid_map_folder_reason(omsi_root_for_merge(), s.folder); !why.empty()) return tr_lit(why.c_str());
    }
    return {};
}

// The finder follows what is on screen; it answers on its own threads.
void tell_finder() {
    auto& s = is();
    const std::string of = s.source == 1 ? path_utf8(s.gtfs) : s.cc;
    if (of != s.finding) {
        s.finding = of;
        s.zone.clear();
        if (s.source == 1) s.finder.own(s.gtfs);
        else s.finder.country(s.cc);
    }
    if (const std::string q = std::string(s.line) + "\n" + s.zone; q != s.asked) {
        s.asked = q;
        s.finder.ask(s.line, s.zone);
    }
}

std::shared_ptr<ImportState::Take> take_of(const std::string& id) {
    for (const auto& t : is().takes)
        if (!t->dropped && t->hit.id == id) return t;
    return nullptr;
}
bool in_map(const ImportState::Take& t) {
    return std::any_of(t.got.begin(), t.got.end(), [](const auto& v) { return is().chosen_at(v) >= 0; });
}
void put_in(const ImportState::Take& t) {
    for (const std::size_t i : rg::there_and_back(t.got)) is().choose(t.got[i], true);
}

void tick(const rg::LineHit& h, bool on) {
    auto& s = is();
    const auto t = take_of(h.id);
    if (t && t->state == 2) { // (its ways stay at hand)
        if (on) put_in(*t);
        else
            for (const auto& v : t->got) s.choose(v, false);
        return;
    }
    if (t) t->dropped = true, t->sweep->stop = true;
    if (!on) return;
    auto n = std::make_shared<ImportState::Take>();
    n->hit = h;
    n->cc = s.source == 1 ? std::string() : s.cc;
    s.takes.push_back(std::move(n));
}

// One file at a time: the next line is often in the same one.
void run_takes() {
    auto& s = is();
    std::erase_if(s.takes, [](const auto& t) { return t->dropped && !t->job.valid(); });
    bool busy = false;
    for (auto& t : s.takes) {
        if (ready(t->job)) {
            t->got = t->job.get();
            {
                std::lock_guard<std::mutex> lk(t->sweep->mu);
                t->error = t->sweep->error;
            }
            t->state = t->got.empty() ? 3 : 2;
            if (!t->dropped && t->state == 2) put_in(*t);
            s.finder.again(); // (that file is on the disk now)
        }
        busy |= t->job.valid();
    }
    if (busy) return;
    for (auto& t : s.takes)
        if (t->state == 0 && !t->dropped) {
            t->state = 1;
            t->job = std::async(std::launch::async, [hit = t->hit, cc = t->cc, dir = gtfs_cache(), sweep = t->sweep] { return rg::ways_of(hit, cc, dir, sweep); });
            break;
        }
}

// "bajando el archivo de su empresa (45 de 209 MB)"
std::string doing(const ImportState::Take& t) {
    if (t.state == 0) return tr_lit("en espera");
    std::string now;
    {
        std::lock_guard<std::mutex> lk(t.sweep->mu);
        now = t.sweep->now;
    }
    const std::uint64_t got = t.sweep->bytes;
    if (got > 0 && got < t.hit.size) {
        char b[64];
        std::snprintf(b, sizeof(b), tr_lit(" (%d de %d MB)"), static_cast<int>(got >> 20), static_cast<int>(t.hit.size >> 20));
        now += b;
    }
    return now;
}

// An OpenStreetMap link was looked up: its line is searched for in its country.
void read_link(const ImportState::Linked& r) {
    auto& s = is();
    const std::string line = r.line.ref.empty() ? r.line.name : r.line.ref;
    if (line.empty()) {
        s.link_said = r.error.empty() ? std::string(tr_lit("Ese link no es de una línea de colectivo.")) : r.error;
        return;
    }
    std::snprintf(s.line, sizeof(s.line), "%s", line.c_str());
    s.zone.clear();
    s.source = 0;
    char b[800];
    if (r.line.cc.empty()) {
        std::snprintf(b, sizeof(b), tr_lit("El link es la línea %s, pero no dice de qué país: elegilo de la lista."), line.c_str());
        s.cc.clear();
        s.go_to = 0;
    } else {
        const auto& who = r.line.op.empty() ? r.line.network : r.line.op;
        std::snprintf(b, sizeof(b), tr_lit("El link es la línea %s de %s. Marcá en la lista la que corresponde."), line.c_str(), (who.empty() ? r.line.place : who + ", " + r.line.place).c_str());
        s.cc = r.line.cc;
        s.go_to = 1;
    }
    s.link_said = b;
}

// Drawn by volunteers or by hand: no agency says so.
bool not_official(const rg::LineVariant& v) { return v.osm_id != 0 || v.gtfs_shape.rfind("own-", 0) == 0; }

// «Armá tu línea»: what is marked there comes back as one more line of the map.
void draw_by_hand(const std::string& ref) {
    if (ImGui::Button(tr_lit("Armá tu línea..."))) {
        auto& s = is();
        open_own_line(s.source == 1 ? std::string() : s.cc, ref, s.opt.satellite, [](const std::vector<rg::LineVariant>& v) {
            auto& t = is();
            if (v.empty()) return;
            std::erase_if(t.chosen, [&](const rg::LineVariant& c) { return c.gtfs_zip == v[0].gtfs_zip; }); // (as it was before)
            for (const auto& l : v) t.choose(l, true);
            t.open = t.focus = true;
            if (t.source == 0 && t.cc.empty()) t.cc = v[0].cc;
            t.step = missing(0).empty() ? 1 : 2;
        });
    }
    tip(tr_lit("Para una línea que nadie publica: marcás en el mapa por dónde va y dónde para, y Feditor arma el resto. No es un recorrido oficial."));
}

// «Líneas de otros años»: the ones that run no more, as they were.
void draw_old() {
    auto& s = is();
    auto& o = s.old;
    if (!ImGui::TreeNodeEx(tr_lit("Líneas de otros años"), ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        tip(tr_lit("Líneas como eran en otro año, aunque ya no existan."));
        return;
    }
    const auto done = [](auto& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    ImGui::PushID("old");
    const float em = ImGui::GetFontSize(), gap = ImGui::GetStyle().ItemSpacing.x, wide = ImGui::GetContentRegionAvail().x;
    const bool busy = o.job.valid();
    ImGui::BeginDisabled(busy);
    ImGui::SetNextItemWidth(wide - em * 15.f - gap * 2);
    bool go = ImGui::InputTextWithHint("##city", tr_lit("Ciudad"), o.city, sizeof(o.city), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 7.f);
    go |= ImGui::InputTextWithHint("##line", tr_lit("Línea"), o.line, sizeof(o.line), ImGuiInputTextFlags_EnterReturnsTrue);
    tip(tr_lit("El número o el nombre. Vacío: todas las de la ciudad."));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 8.f);
    ImGui::InputInt("##year", &o.year, 1, 5);
    static const int s_this_year = [] { SYSTEMTIME t{}; GetLocalTime(&t); return static_cast<int>(t.wYear); }();
    o.year = (std::clamp)(o.year, 1890, s_this_year);
    tip(tr_lit("El año que querés."));
    ImGui::EndDisabled();
    if (busy) {
        if (ImGui::Button((std::string(tr_lit("Detener")) + "##old").c_str())) o.sweep->stop = true;
    } else {
        ImGui::BeginDisabled(!o.city[0]);
        go |= ImGui::Button((std::string(tr_lit("Buscar")) + "##old").c_str());
        ImGui::EndDisabled();
        if (go && o.city[0]) {
            o.sweep = std::make_shared<rg::OldSweep>();
            o.lines.clear(), o.error.clear(), o.silent.clear(), o.seen = -1;
            o.job = std::async(std::launch::async, [w = o.sweep, city = std::string(o.city), line = std::string(o.line), y = o.year, cache = omsi_root_for_merge() / ".feditor" / "gtfs"] {
                rg::search_old_lines(city, line, y, cache, w);
            });
        }
    }
    if (o.sweep) {
        std::lock_guard<std::mutex> lk(o.sweep->mu);
        if (o.sweep->version != o.seen) o.seen = o.sweep->version, o.lines = o.sweep->lines;
        o.now = o.sweep->now, o.error = o.sweep->error, o.silent = o.sweep->silent;
    }
    if (done(o.job)) o.job.get();
    if (busy) {
        char b[200];
        std::snprintf(b, sizeof(b), "%s  %s  %.1f MB", tr_lit("Buscando..."), o.now.c_str(), static_cast<double>(o.sweep->bytes) / 1e6);
        ImGui::SameLine();
        ImGui::TextDisabled("%s", fit(b, ImGui::GetContentRegionAvail().x).c_str());
    }
    if (done(o.take)) {
        auto [v, e] = o.take.get();
        o.error.clear();
        if (v.empty()) {
            if (o.sweep) {
                std::lock_guard<std::mutex> lk(o.sweep->mu);
                o.sweep->error = e;
            }
        } else {
            for (const auto& l : v) s.choose(l, true);
            if (s.source == 0 && s.cc.empty()) s.cc = v[0].cc;
            o.got[o.taking] = std::move(v);
        }
        o.taking.clear();
    }
    const auto key = [](const rg::OldLine& l) { return std::to_string(l.from) + "|" + std::to_string(l.year) + "|" + std::to_string(l.v.osm_id) + "|" + l.v.gtfs_shape + "|" + path_utf8(l.v.gtfs_zip); };
    if (!o.lines.empty()) {
        ImGui::BeginChild("##old_lines", ImVec2(0.f, (std::min)(static_cast<float>(o.lines.size()), 7.f) * ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y * 2), ImGuiChildFlags_Borders);
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(o.lines.size()), ImGui::GetFrameHeightWithSpacing());
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& l = o.lines[static_cast<std::size_t>(i)];
                const std::string k = key(l);
                std::string when = l.from == 0 ? std::to_string(l.year) : l.since.empty() && l.until.empty() ? std::string() : l.since + " - " + l.until;
                std::string t = l.v.ref + "   " + ends_of(l.v) + "  ·  " + when;
                if (const auto& w = l.v.op.empty() ? l.v.network : l.v.op; !w.empty()) t += "  ·  " + w;
                const auto got = o.got.find(k);
                bool on = got != o.got.end() && std::any_of(got->second.begin(), got->second.end(), [&](const rg::LineVariant& c) { return s.chosen_at(c) >= 0; });
                ImGui::PushID(i);
                ImGui::BeginDisabled(o.take.valid());
                if (o.taking == k) t = std::string(tr_lit("Descargando...")) + "  " + t;
                if (ImGui::Checkbox((fit(t, ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - 8.f) + "###old").c_str(), &on)) {
                    if (got != o.got.end()) {
                        for (const auto& c : got->second) s.choose(c, on);
                    } else if (on) {
                        o.taking = k;
                        o.take = std::async(std::launch::async, [l, dir = omsi_root_for_merge() / ".feditor" / "lineas_viejas"] {
                            std::string e;
                            auto v = rg::take_old_line(l, dir, e);
                            return std::pair{std::move(v), std::move(e)};
                        });
                    }
                }
                ImGui::EndDisabled();
                ImGui::PopID();
                tip((t + (l.v.name.empty() ? "" : "\n" + l.v.name) + "\n" + (l.from == 0 ? "OpenStreetMap" : l.from == 1 ? "OpenHistoricalMap" : "GTFS")).c_str());
            }
        ImGui::EndChild();
        if (!s.chosen.empty()) {
            char b[96];
            std::snprintf(b, sizeof(b), tr_lit("Marcadas para el mapa: %d"), static_cast<int>(s.chosen.size()));
            ImGui::TextUnformatted(b);
        }
    }
    if (!o.error.empty()) say(o.error.c_str(), theme::rgb(theme::warning));
    for (const auto& w : o.silent)
        if (!busy) say((std::string(tr_lit("No respondió: ")) + w).c_str(), theme::rgb(theme::warning));
    if (!busy && o.sweep && o.lines.empty() && o.error.empty()) say(tr_lit("No hay nada guardado de esa línea en ese año. Probá otro año, o dibujala con «Armá tu línea»."), theme::rgb(theme::warning));
    say_dim(tr_lit("Vienen incluidas Lucca y Viareggio 2005, con las paradas y los horarios de entonces (gracias, Luciano)."));
    say_dim(tr_lit("Desde 2012 sale de la historia de OpenStreetMap. De antes, como 2007, sólo hay lo que esté en OpenHistoricalMap o en archivos viejos. Las calles son las de hoy y los horarios, inventados."));
    ImGui::PopID();
}

// A train's or a tram's line, by its relation, from one station to another.
void draw_rail(bool& next) {
    auto& s = is();
    static char link[160]{}, from[80]{}, to[80]{};
    static std::string said;
    using Found = std::pair<std::vector<rg::LineVariant>, std::string>;
    static std::future<Found> job;
    ImGui::SeparatorText(tr_lit("Ramal de tren o de tranvía"));
    ImGui::PushID("rail");
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##rail_link", "https://www.openstreetmap.org/relation/...", link, sizeof(link));
    tip(tr_lit("El link o el número de la relación de OpenStreetMap del ramal. El mapa lleva sus vías, sus estaciones y los viajes para manejar el tren."));
    const char* const go = tr_lit("Agregar ramal");
    const float gap = ImGui::GetStyle().ItemSpacing.x, bw = ImGui::CalcTextSize(go).x + ImGui::GetStyle().FramePadding.x * 2.f + 8.f;
    const float w = (std::max)(60.f, (ImGui::GetContentRegionAvail().x - bw - gap * 2) / 2);
    ImGui::SetNextItemWidth(w);
    ImGui::InputTextWithHint("##rail_from", tr_lit("Desde (estación)"), from, sizeof(from));
    tip(tr_lit("Vacío: el ramal entero."));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(w);
    ImGui::InputTextWithHint("##rail_to", tr_lit("Hasta (estación)"), to, sizeof(to));
    tip(tr_lit("Vacío: el ramal entero."));
    ImGui::SameLine();
    const bool can = rg::pasted_relation(link) > 0 && !job.valid();
    ImGui::BeginDisabled(!can);
    if (ImGui::Button(go, ImVec2(bw, 0.f))) {
        said.clear();
        job = std::async(std::launch::async, [l = std::string(link), a = std::string(from), b = std::string(to)] {
            Found f;
            f.first = rg::rail_line(l, a, b, f.second);
            return f;
        });
    }
    ImGui::EndDisabled();
    if (!can && !job.valid()) tip(tr_lit("Falta pegar el link o el número de la relación."));
    if (job.valid()) say_dim(tr_lit("Buscando..."));
    if (ready(job)) {
        auto [v, err] = job.get();
        said = v.empty() ? err : std::string();
        for (const auto& l : v) s.choose(l, true);
        next = next || !v.empty();
    }
    if (!said.empty()) say(said.c_str(), theme::rgb(theme::warning));
    ImGui::PopID();
}

// The other ways in: a file of one's own, a link.
void draw_more(bool& next) {
    auto& s = is();
    if (!ImGui::CollapsingHeader(tr_lit("Más opciones"))) {
        tip(tr_lit("Otras formas de encontrar la línea: con un archivo GTFS tuyo o con un link de OpenStreetMap."));
        return;
    }
    const float x = (std::max)(ImGui::CalcTextSize(tr_lit("Archivo GTFS (.zip)")).x, ImGui::CalcTextSize(tr_lit("Link de OpenStreetMap")).x) + 24.f;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Archivo GTFS (.zip)"));
    ImGui::SameLine(x);
    ImGui::BeginDisabled(s.netex_job.valid());
    if (ImGui::Button((s.gtfs.empty() ? std::string(tr_lit("Elegir archivo...")) : path_utf8(s.gtfs.filename())).c_str(), ImVec2(-1.f, 0.f))) {
        wchar_t file[MAX_PATH]{};
        OPENFILENAMEW o{};
        o.lStructSize = sizeof(o);
        o.hwndOwner = GetActiveWindow();
        o.lpstrFilter = L"GTFS, NeTEx (*.zip; *.xml; *.gz)\0*.zip;*.xml;*.gz\0";
        o.lpstrFile = file;
        o.nMaxFile = MAX_PATH;
        o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&o)) {
            const fs::path f = file;
            s.netex_said.clear();
            std::wstring ext = f.extension().wstring();
            for (auto& c : ext) c = static_cast<wchar_t>(std::towlower(c));
            if (ext == L".xml" || ext == L".gz")
                s.netex_job = std::async(std::launch::async, [f, to = gtfs_cache() / L"netex" / (f.stem().wstring() + L".zip")] { return rg::convert_netex_file(f, to); });
            else s.gtfs = f, s.source = 1, s.link_said.clear(), next = true;
        }
    }
    ImGui::EndDisabled();
    if (ready(s.netex_job)) {
        const auto r = s.netex_job.get();
        if (r.error.empty()) s.gtfs = r.gtfs_zip, s.source = 1, s.link_said.clear(), next = true;
        else s.netex_said = r.error;
        log::info("netex: " + (r.error.empty() ? std::to_string(r.routes) + " lines, " + std::to_string(r.stops) + " stops, " + std::to_string(r.trips) + " journeys; " + r.notes : r.error));
    }
    tip(tr_lit("Un archivo GTFS que ya tengas: el .zip con recorridos, paradas y horarios que publican las empresas."));
    if (s.netex_job.valid()) say_dim(tr_lit("Leyendo el archivo NeTEx..."));
    else if (!s.netex_said.empty()) say(s.netex_said.c_str(), theme::rgb(theme::warning));
    else say_dim(tr_lit("También sirve un NeTEx (.xml o .xml.gz)."));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Link de OpenStreetMap"));
    ImGui::SameLine(x);
    const char* const go = tr_lit("Buscar");
    const float bw = ImGui::CalcTextSize(go).x + ImGui::GetStyle().FramePadding.x * 2.f + 8.f;
    ImGui::SetNextItemWidth(-bw - ImGui::GetStyle().ItemSpacing.x);
    const bool enter = ImGui::InputTextWithHint("##relation", "https://www.openstreetmap.org/relation/...", s.link, sizeof(s.link), ImGuiInputTextFlags_EnterReturnsTrue);
    tip(tr_lit("El link o el número de una relación de OpenStreetMap: sirve para saber qué línea es. El recorrido, las paradas y el horario salen de los datos oficiales (GTFS)."));
    ImGui::SameLine();
    const bool can = rg::pasted_relation(s.link) > 0 && !s.link_job.valid();
    ImGui::BeginDisabled(!can);
    if (ImGui::Button(go, ImVec2(bw, 0.f)) || (enter && can)) {
        s.link_said.clear();
        s.link_job = std::async(std::launch::async, [link = std::string(s.link)] {
            ImportState::Linked r;
            r.line = rg::line_of_link(link, r.error);
            return r;
        });
    }
    ImGui::EndDisabled();
    if (!can && !s.link_job.valid()) tip(tr_lit("Falta pegar el link o el número de la relación."));
    if (s.link_job.valid()) say_dim(tr_lit("Buscando..."));
    draw_rail(next);
    draw_old();
    ImGui::PushID("more"); // (the same button may be higher up)
    draw_by_hand({});
    ImGui::PopID();
}

void step_country(bool& next) {
    auto& s = is();
    say_dim(tr_lit("¿En qué país anda la línea? La ciudad no hace falta: en el paso siguiente la buscás por número o por nombre."));
    const auto known = s.finder.countries();
    if (s.cc.empty() && s.link_said.empty() && known->ready) s.cc = known->recent.empty() ? s.home : known->recent[0];
    if (!s.link_said.empty()) say(s.link_said.c_str(), theme::rgb(theme::warning));
    if (std::exchange(s.type_here, false)) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1.f);
    const bool enter = ImGui::InputTextWithHint("##land", tr_lit("Buscar país"), s.land, sizeof(s.land), ImGuiInputTextFlags_EnterReturnsTrue);
    guide_mark("route_search");
    tip(tr_lit("Escribí parte del nombre y tocá el país de la lista. Con Enter se elige el primero."));
    const auto& all = lands();
    const std::string nd = rg::plain_text(s.land);
    static float s_below = 60.f; // (what goes under the list, as tall as it was in the last frame)
    ImGui::BeginChild("##lands", ImVec2(0.f, (std::max)(170.f, ImGui::GetContentRegionAvail().y - s_below - ImGui::GetStyle().ItemSpacing.y)), ImGuiChildFlags_Borders);
    const float name_x = ImGui::GetStyle().WindowPadding.x + ImGui::CalcTextSize("WW").x + 16.f, right = ImGui::GetContentRegionMax().x;
    const Land* first = nullptr;
    const auto row = [&](const Land& l) {
        if (!first) first = &l;
        ImGui::PushID(l.cc.c_str());
        if (ImGui::Selectable("##land", s.source == 0 && s.cc == l.cc)) s.cc = l.cc, s.source = 0, s.link_said.clear(), next = true;
        ImGui::SameLine(ImGui::GetStyle().WindowPadding.x);
        ImGui::TextColored(theme::rgb(theme::accent), "%s", l.cc.c_str());
        ImGui::SameLine(name_x);
        ImGui::TextUnformatted(l.name.c_str());
        if (const auto n = known->files.find(l.cc); n != known->files.end()) {
            char b[96];
            std::snprintf(b, sizeof(b), n->second == 1 ? tr_lit("%d archivo oficial") : tr_lit("%d archivos oficiales"), n->second);
            ImGui::SameLine(right - ImGui::CalcTextSize(b).x);
            ImGui::TextDisabled("%s", b);
        }
        ImGui::PopID();
    };
    const auto at_top = [&](const char* title, const std::vector<std::string>& v) {
        ImGui::PushID(title);
        ImGui::TextDisabled("%s", title);
        for (const auto& c : v)
            if (const auto l = std::find_if(all.begin(), all.end(), [&](const Land& k) { return k.cc == c; }); l != all.end()) row(*l);
        ImGui::PopID();
        ImGui::Separator();
    };
    if (nd.empty() && !all.empty() && known->ready) {
        if (!known->recent.empty()) at_top(tr_lit("Los últimos que usaste"), known->recent);
        else if (!s.home.empty()) at_top(tr_lit("El de tu Windows"), {s.home});
    }
    for (const auto& l : all)
        if (nd.empty() || l.plain.find(nd) != std::string::npos || (nd.size() == 2 && lower(l.cc) == nd)) row(l);
    if (!first && !all.empty()) say_dim(tr_lit("Ningún país con ese nombre."));
    ImGui::EndChild();
    if (enter && first) s.cc = first->cc, s.source = 0, s.link_said.clear(), next = true;
    const float y0 = ImGui::GetCursorPosY();
    draw_more(next);
    if (!live_map_dir().empty()) {
        const bool busy = rg::global_job().snapshot().running;
        if (ImGui::CollapsingHeader(tr_lit("Actualizar el mapa abierto"))) draw_update(busy);
        else tip(tr_lit("Rehace el mapa abierto con las mejoras de esta versión, en su misma carpeta y sin perder tus cambios."));
        if (ImGui::CollapsingHeader(tr_lit("Ampliar el mapa abierto"))) draw_extend(busy);
        else tip(tr_lit("Suma tiles con calles y casas reales al borde del mapa que tenés abierto, sin tocar lo que ya tiene."));
        if (ImGui::CollapsingHeader(tr_lit("Cambiar el bus de las líneas del mapa abierto"))) {
            static std::string s_bus = "Vehicles\\MAN_NL_NG\\MAN_EN92_main.bus";
            ImGui::SetNextItemWidth(-120.f);
            bus_combo("##openbus", s_bus);
            ImGui::SameLine();
            if (ImGui::Button(tr_lit("Aplicar"), ImVec2(-1.f, 0.f))) request_set_bus(s_bus);
            tip(tr_lit("Pone este bus en los horarios del mapa abierto. El mapa no cambia."));
            static std::string s_map, s_depot;
            draw_ai_source(omsi_root_for_merge(), s_map, s_depot);
            ImGui::BeginDisabled(s_map.empty());
            if (ImGui::Button((std::string(tr_lit("Aplicar")) + "##ai").c_str(), ImVec2(-1.f, 0.f))) request_set_traffic(s_map, s_depot);
            ImGui::EndDisabled();
        } else tip(tr_lit("Pone este bus en los horarios del mapa abierto. El mapa no cambia."));
    }
    s_below = (std::max)(0.f, ImGui::GetCursorPosY() - y0);
}

// How far the search is, who did not answer, and what can be done about it.
void draw_state(const rg::LineFinder::View& v) {
    auto& s = is();
    char b[800]; // (a sentence in Russian takes twice the bytes)
    if (v.reading && v.left > 0) {
        if (ImGui::SmallButton((std::string(tr_lit("Detener")) + "##find").c_str())) s.finder.stop();
        tip(tr_lit("Deja de revisar empresas. Lo que ya apareció queda, y podés seguir cuando quieras."));
        ImGui::SameLine();
        std::snprintf(b, sizeof(b), tr_lit("Empresas revisadas: %d de %d"), v.files - v.left, v.files);
        ImGui::ProgressBar(static_cast<float>(v.files - v.left) / static_cast<float>((std::max)(1, v.files)), ImVec2(-1.f, ImGui::GetTextLineHeight() + 4.f), b);
        if (v.first) {
            std::snprintf(b, sizeof(b), tr_lit("Es la primera vez en este país: leo sólo la lista de líneas de cada empresa, no sus archivos enteros (%.1f MB hasta ahora). Queda en tu PC: después es inmediato y anda sin internet."), v.mb);
            say_dim(b);
        }
    } else if (v.reading) {
        say_dim(v.files > 0 ? tr_lit("Mirando si hay empresas nuevas...") : tr_lit("Buscando las empresas de este país..."));
    } else if (v.stopped && v.left > 0) {
        std::snprintf(b, sizeof(b), tr_lit("Búsqueda detenida: faltan %d empresas."), v.left);
        ImGui::TextColored(theme::rgb(theme::warning), "%s", b);
        ImGui::SameLine();
        if (ImGui::SmallButton(tr_lit("Seguir buscando"))) s.finder.retry();
    } else if (!v.own && v.files > 0) {
        std::snprintf(b, sizeof(b), tr_lit("%d empresas revisadas, %d recorridos en la lista."), v.files, v.lines);
        ImGui::TextDisabled("%s", b);
    }
    if (v.reading) return;
    if (!v.error.empty()) {
        say(v.lines > 0 && !v.own ? tr_lit("No pude actualizar la lista (¿sin conexión?): uso la que está guardada en tu PC.") : v.error.c_str(), theme::rgb(theme::warning));
        if (!v.own && ImGui::SmallButton((std::string(tr_lit("Reintentar")) + "##all").c_str())) s.finder.retry();
    } else if (!v.silent.empty()) {
        if (ImGui::SmallButton((std::string(tr_lit("Reintentar")) + "##silent").c_str())) s.finder.retry();
        tip(tr_lit("Vuelve a preguntarles sólo a las que no respondieron."));
        ImGui::SameLine();
        std::snprintf(b, sizeof(b), v.silent.size() == 1 ? tr_lit("%d empresa no respondió: ") : tr_lit("%d empresas no respondieron: "), static_cast<int>(v.silent.size()));
        std::string who;
        for (std::size_t i = 0; i < v.silent.size() && i < 25; ++i) who += (i ? ", " : "") + v.silent[i];
        if (v.silent.size() > 25) who += "...";
        ImGui::TextColored(theme::rgb(theme::warning), "%s", fit(b + who, ImGui::GetContentRegionAvail().x).c_str());
        tip(who.c_str());
    }
}

// No agency has it: whether OpenStreetMap knows of it, to take it from there.
void draw_osm(const rg::LineFinder::View& v) {
    auto& s = is();
    if (v.osm_state == 0 && !v.text.empty() && ImGui::SmallButton((std::string(tr_lit("Buscar")) + ": OpenStreetMap##ask").c_str())) s.finder.try_osm(); // (what one types goes there only with this)
    if (v.osm_state == 1) say_dim(tr_lit("Miro si al menos figura en OpenStreetMap..."));
    else if (v.osm_state == 3) say_dim(tr_lit("OpenStreetMap no respondió, así que no sé si figura ahí."));
    else if (v.osm_state == 2 && v.osm.empty()) say_dim(tr_lit("Tampoco figura en OpenStreetMap: revisá cómo está escrita."));
    else if (v.osm_state == 2) {
        // (an agency that did not answer may have the official one: that one goes first)
        const bool may = v.silent.empty();
        say(may ? tr_lit("En OpenStreetMap sí figura. No es el recorrido oficial: lo dibujan voluntarios, y puede estar viejo o incompleto. Si te sirve igual, marcalo:")
                : tr_lit("En OpenStreetMap sí figura, pero no es el recorrido oficial. Primero tocá Reintentar: quizás lo tenga una de las empresas que no respondieron."),
            theme::rgb(theme::warning));
        for (std::size_t i = 0; i < v.osm.size() && i < 8; ++i) {
            const auto& l = v.osm[i];
            std::string t = l.ref + "   " + ends_of(l);
            for (const auto* w : {l.op.empty() ? &l.network : &l.op, &l.place})
                if (!w->empty()) t += "  ·  " + *w;
            bool on = s.chosen_at(l) >= 0;
            ImGui::PushID(static_cast<int>(i));
            ImGui::BeginDisabled(!may && !on);
            if (ImGui::Checkbox((fit(t, ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - 8.f) + "###osm").c_str(), &on)) s.choose(l, on);
            ImGui::EndDisabled();
            ImGui::PopID();
            tip(t.c_str());
        }
    }
}

// Nothing found: why, and what to try.
void draw_none(const rg::LineFinder::View& v) {
    auto& s = is();
    char b[800];
    if (v.reading) {
        if (v.left > 0) {
            std::snprintf(b, sizeof(b), tr_lit("Todavía no apareció: quedan %d empresas por revisar."), v.left);
            say_dim(b);
        }
        return;
    }
    const std::string land = rg::country_name(s.cc);
    if (!v.error.empty() && v.lines == 0) {
        // (said above)
    } else if (v.own) {
        std::snprintf(b, sizeof(b), tr_lit("Ese archivo no tiene «%s». Borrá lo escrito para ver todas sus líneas."), v.text.c_str());
        say(b, theme::rgb(theme::warning));
        return;
    } else if (v.files == 0) {
        std::snprintf(b, sizeof(b), tr_lit("Ninguna empresa de %s publica sus recorridos (GTFS) en los catálogos que se consultan."), land.c_str());
        say(b, theme::rgb(theme::warning));
    } else if (v.text.empty()) {
        std::snprintf(b, sizeof(b), tr_lit("Los datos oficiales de %s no traen líneas de colectivo."), land.c_str());
        say(b, theme::rgb(theme::warning));
    } else {
        std::snprintf(b, sizeof(b), tr_lit("Ninguna empresa de %s tiene «%s» en sus datos oficiales."), land.c_str(), v.text.c_str());
        say(b, theme::rgb(theme::warning));
    }
    if (!v.silent.empty()) say_dim(tr_lit("Puede estar en una de las que no respondieron: tocá Reintentar."));
    draw_osm(v);
    ImGui::Spacing();
    if (!v.own) {
        draw_by_hand(v.text);
        ImGui::SameLine();
        say_dim(tr_lit("Marcala vos en el mapa (no oficial)."));
        ImGui::Spacing();
    }
    ImGui::TextUnformatted(tr_lit("Qué podés probar:"));
    const auto idea = [](const char* t) {
        ImGui::Bullet();
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted(t);
        ImGui::PopTextWrapPos();
    };
    if (!v.text.empty()) idea(tr_lit("Sólo el número, sin el ramal: 118 en vez de 118A."));
    if (!v.text.empty()) idea(tr_lit("El nombre de la empresa, o el barrio o la estación donde termina."));
    idea(tr_lit("El archivo GTFS (.zip) de la empresa, si lo tenés o lo publica en su página: está en Más opciones."));
    idea(tr_lit("El link de la línea en OpenStreetMap, también en Más opciones: dice qué número y de qué país es."));
    ImGui::Spacing();
    bool there = false; // (a file is looked through right here)
    draw_more(there);
}

// The lines found, under the name of each company and the place it works in.
void draw_hits(const rg::LineFinder::View& v, float height) {
    auto& s = is();
    struct Row {
        std::size_t hit;
        int way; // -2: its company; -1: the line; else one of its ways
    };
    static std::vector<Row> s_rows;
    s_rows.clear();
    const auto open = take_of(s.open_id);
    for (std::size_t i = 0; i < v.hits.size(); ++i) {
        const auto& h = v.hits[i];
        if (i == 0 || h.firm() != v.hits[i - 1].firm() || h.line.zone != v.hits[i - 1].line.zone) s_rows.push_back({i, -2});
        s_rows.push_back({i, -1});
        if (open && open->state == 2 && open->hit.id == h.id)
            for (int k = 0; k < static_cast<int>(open->got.size()); ++k) s_rows.push_back({i, k});
    }
    ImGui::BeginChild("##dirs", ImVec2(0.f, height), ImGuiChildFlags_Borders);
    const float under = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x, right = ImGui::GetContentRegionMax().x;
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(s_rows.size()), ImGui::GetFrameHeightWithSpacing());
    while (clip.Step())
        for (int n = clip.DisplayStart; n < clip.DisplayEnd; ++n) {
            const Row row = s_rows[static_cast<std::size_t>(n)];
            const auto& h = v.hits[row.hit];
            if (row.way == -2) {
                const std::string t = h.firm() + (h.line.zone.empty() || h.line.zone == h.firm() ? "" : "  ·  " + h.line.zone);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(theme::rgb(theme::accent), "%s", fit(t, ImGui::GetContentRegionAvail().x).c_str());
                tip(t.c_str());
                continue;
            }
            ImGui::PushID(h.id.c_str());
            ImGui::PushID(row.way);
            if (row.way >= 0) {
                const auto& l = open->got[static_cast<std::size_t>(row.way)];
                std::string t = sign_of(l);
                char b[64];
                if (l.km > 0) std::snprintf(b, sizeof(b), "  ·  %.1f km", l.km), t += b;
                if (l.stops > 0) t += "  ·  ", std::snprintf(b, sizeof(b), tr_lit("%d paradas"), l.stops), t += b;
                if (l.part == 1) t += std::string("  ·  ") + tr_lit("tramo");
                bool on = s.chosen_at(l) >= 0;
                ImGui::Indent(under);
                if (ImGui::Checkbox((fit(t, ImGui::GetContentRegionAvail().x - under) + "###on").c_str(), &on)) s.choose(l, on);
                tip((t + "\n\n" + (l.part == 1 ? tr_lit("Su empresa hace esta línea por tramos: con todos marcados, el mapa la lleva entera.") : tr_lit("Marcá la ida y la vuelta de un mismo ramal."))).c_str());
                ImGui::Unindent(under);
            } else {
                const auto t = take_of(h.id);
                bool on = t && (t->state < 2 || (t->state == 2 && in_map(*t)));
                const bool more = t && t->state == 2 && t->got.size() > 1;
                const int mb = static_cast<int>((h.size + (1u << 19)) >> 20);
                std::string how;
                if (t && t->state < 2) how = doing(*t);
                else if (more) how = s.open_id == h.id ? tr_lit("Cerrar") : std::string(tr_lit("Recorridos")) + " (" + std::to_string(t->got.size()) + ")";
                else {
                    how = h.feed->old ? tr_lit("horario oficial, viejo") : tr_lit("horario oficial");
                    if (!h.here && mb > 0) how += " · " + std::to_string(mb) + " MB";
                }
                const float hw = ImGui::CalcTextSize(how.c_str()).x + (more ? ImGui::GetStyle().FramePadding.x * 2.f : 0.f);
                const std::string text = h.line.ref + (h.line.name.empty() ? "" : "   " + h.line.name);
                if (ImGui::Checkbox((fit(text, ImGui::GetContentRegionAvail().x - under - hw - 14.f) + "###on").c_str(), &on)) tick(h, on);
                if (ImGui::IsItemHovered()) {
                    std::string d = text + "\n" + h.firm() + (h.line.zone.empty() ? "" : "  ·  " + h.line.zone) + "\n\n" + tr_lit("Recorrido, paradas y horarios salen de los datos oficiales de su empresa (GTFS).");
                    if (h.feed->old) d += std::string("\n") + tr_lit("Son datos viejos: la empresa ya no los actualiza.");
                    if (h.line.name.empty()) d += std::string("\n") + tr_lit("La lista no dice de dónde a dónde va: se ve al marcarla.");
                    if (!h.here && mb > 0) {
                        char b[500];
                        std::snprintf(b, sizeof(b), tr_lit("Al marcarla se baja el archivo de su empresa (%d MB), una sola vez: sirve para todas sus líneas."), mb);
                        d += std::string("\n") + b;
                    }
                    d += std::string("\n\n") + tr_lit("Al marcarla entran la ida y la vuelta, si su empresa las publica juntas.");
                    if (!h.feed->license.empty()) d += "\n" + h.feed->license;
                    tip(d.c_str());
                }
                ImGui::SameLine(right - hw);
                if (more) {
                    if (ImGui::SmallButton((how + "###more").c_str())) s.open_id = s.open_id == h.id ? std::string() : h.id;
                    tip(tr_lit("Muestra cada recorrido de la línea por separado, para elegir uno."));
                } else {
                    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(t && t->state < 2 ? theme::accent : h.feed->old ? theme::muted : theme::success));
                    ImGui::TextUnformatted(how.c_str());
                    ImGui::PopStyleColor();
                }
            }
            ImGui::PopID();
            ImGui::PopID();
        }
    ImGui::EndChild();
}

// The whole list at once. Not a country's: each company's file is fetched, and the map would be all the land between them.
void draw_all(const rg::LineFinder::View& v) {
    constexpr int kMost = 150;
    const int shown = static_cast<int>(v.hits.size());
    const bool few = shown <= kMost && shown == v.found;
    const auto marked = [](const rg::LineHit& h) {
        const auto t = take_of(h.id);
        return t && (t->state < 2 || (t->state == 2 && in_map(*t)));
    };
    ImGui::BeginDisabled(!few);
    if (ImGui::Button(tr_lit("Seleccionar todo")))
        for (const auto& h : v.hits)
            if (!marked(h)) tick(h, true);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        char b[500];
        if (few) {
            std::map<const void*, std::uint64_t> files; // (one for all the lines of a company)
            for (const auto& h : v.hits)
                if (!h.here) files[h.feed.get()] = h.size;
            std::uint64_t all = 0;
            for (const auto& [f, size] : files) all += size;
            std::snprintf(b, sizeof(b), tr_lit("Marca todas las líneas de la lista. Archivos por bajar: %d MB."), static_cast<int>((all + (1u << 19)) >> 20));
        } else {
            std::snprintf(b, sizeof(b), tr_lit("Son demasiadas para un mapa: escribí la empresa o la ciudad, o elegí una zona, hasta que queden %d o menos."), kMost);
        }
        ImGui::SetTooltip("%s", b);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Ninguna")))
        for (const auto& h : v.hits)
            if (marked(h)) tick(h, false);
    tip(tr_lit("Saca del mapa todas las líneas de la lista."));
    ImGui::SameLine();
    int on = 0;
    for (const auto& h : v.hits) on += marked(h) ? 1 : 0;
    ImGui::TextDisabled(tr_lit("%d de %d"), on, shown);
}

// The files under way and the ones that could not be had.
void draw_takes() {
    auto& s = is();
    int rows = 0, more = 0; // (all of a list ticked at once: only the first ones)
    for (std::size_t i = 0; i < s.takes.size(); ++i) {
        const auto t = s.takes[i];
        if (t->dropped || t->state == 2) continue;
        if (++rows > 4) {
            ++more;
            continue;
        }
        ImGui::PushID(2000 + static_cast<int>(i));
        const std::string line = std::string(tr_lit("Línea")) + " " + t->hit.line.ref + ": ";
        if (t->state < 2) {
            if (ImGui::SmallButton(tr_lit("Detener"))) tick(t->hit, false);
            tip(tr_lit("Deja de bajar los datos oficiales: la línea no entra en el mapa."));
            ImGui::SameLine();
            say_dim((line + doing(*t)).c_str());
        } else {
            if (ImGui::SmallButton(tr_lit("Reintentar"))) tick(t->hit, true);
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) t->dropped = true;
            ImGui::SameLine();
            say((line + t->error).c_str(), theme::rgb(theme::warning));
        }
        ImGui::PopID();
    }
    if (more > 0) {
        char b[200];
        std::snprintf(b, sizeof(b), tr_lit("y %d líneas más"), more);
        say_dim(b);
    }
}

void step_line() {
    auto& s = is();
    const auto view = s.view; // (the finder may bring another one meanwhile)
    const auto& v = *view;
    const bool own = s.source == 1;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(theme::rgb(theme::accent), "%s", own ? "GTFS" : s.cc.c_str());
    ImGui::SameLine();
    ImGui::TextUnformatted((own ? path_utf8(s.gtfs.filename()) : rg::country_name(s.cc)).c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton(tr_lit("Cambiar país"))) s.go_to = 0;
    tip(tr_lit("Vuelve a la lista de países. Las líneas que ya marcaste quedan."));
    if (!s.link_said.empty()) say_dim(s.link_said.c_str());
    const bool zones = v.zones.size() > 1 || !s.zone.empty();
    if (std::exchange(s.type_here, false)) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(zones ? ImGui::GetContentRegionAvail().x * 0.62f : -1.f);
    if (ImGui::InputTextWithHint("##line", tr_lit("Número o nombre: 118, Metropol, Linea 60"), s.line, sizeof(s.line))) s.zone.clear(), s.link_said.clear();
    guide_mark("route_search");
    tip(tr_lit("El número, el nombre de la empresa, un barrio o la estación donde termina, o varias cosas juntas: 60 Tigre."));
    if (zones) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.f);
        if (ImGui::BeginCombo("##zone", s.zone.empty() ? tr_lit("Todas las zonas") : s.zone.c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ImGui::Selectable(tr_lit("Todas las zonas"), s.zone.empty())) s.zone.clear();
            for (const auto& [zone, n] : v.zones)
                if (ImGui::Selectable((zone + " (" + std::to_string(n) + ")##" + zone).c_str(), zone == s.zone)) s.zone = zone;
            ImGui::EndCombo();
        }
        tip(tr_lit("Opcional: deja sólo las de una ciudad o provincia. El número es cuántas líneas de la búsqueda hay ahí."));
    }
    const bool mine = v.own == own && (own || v.cc == s.cc); // (else it still answers for the country before)
    if (mine) draw_state(v);
    static float s_below = 60.f; // (what goes under the list, as tall as it was in the last frame)
    if (mine && !v.hits.empty()) {
        char b[500];
        const int shown = static_cast<int>(v.hits.size());
        if (shown < v.found) std::snprintf(b, sizeof(b), tr_lit("Hay %d y muestro las primeras %d: escribí el número, la empresa o el barrio para achicar la lista."), v.found, shown);
        else std::snprintf(b, sizeof(b), tr_lit("Encontré %d. Marcá la tuya:"), v.found);
        if (v.loose) {
            char c[700];
            std::snprintf(c, sizeof(c), tr_lit("Ninguna dice «%s»: los datos oficiales no siempre nombran la ciudad. Estas son todas las que llevan ese número. Si la tuya no está, puede ser de temporada: esos datos sólo traen las que circulan ahora."), v.text.c_str());
            say(c, theme::rgb(theme::warning));
            if (!v.reading) draw_osm(v);
        }
        say(b, ImGui::GetStyleColorVec4(ImGuiCol_Text));
        draw_all(v);
        draw_hits(v, (std::max)(170.f, ImGui::GetContentRegionAvail().y - s_below - ImGui::GetStyle().ItemSpacing.y));
    } else if (mine && v.text == s.line) {
        draw_none(v);
    }
    const float y0 = ImGui::GetCursorPosY();
    if (mine && !own && !v.hits.empty() && !v.reading && !v.text.empty()) {
        char b[400];
        std::snprintf(b, sizeof(b), tr_lit("¿No está la de tu ciudad? Escribí también la ciudad, después de «%s»: si su empresa no la publica, ahí te digo qué podés hacer."), v.text.c_str());
        say_dim(b);
    }
    if (s.far_away) say(tr_lit("Esa línea es de otra ciudad, a más de 150 km de las elegidas: sacá primero las otras."), theme::rgb(theme::warning));
    draw_takes();
    if (!s.chosen.empty()) {
        ImGui::Text(tr_lit("El mapa lleva %d recorridos:"), static_cast<int>(s.chosen.size()));
        ImGui::SameLine();
        if (ImGui::SmallButton(tr_lit("Sumar otra línea"))) s.line[0] = '\0', s.zone.clear(), s.link_said.clear(), s.type_here = true;
        tip(tr_lit("Vacía el buscador para agregar otra línea al mismo mapa. Las elegidas quedan, y después se pueden manejar todas."));
        const float row = ImGui::GetTextLineHeightWithSpacing() + 2.f;
        ImGui::BeginChild("##chosen", ImVec2(0.f, row * static_cast<float>((std::min)(s.chosen.size(), std::size_t{4})) + 4.f));
        int gone = -1;
        for (std::size_t i = 0; i < s.chosen.size(); ++i) {
            const auto& l = s.chosen[i];
            ImGui::PushID(1000 + static_cast<int>(i));
            if (ImGui::SmallButton("x")) gone = static_cast<int>(i);
            tip(tr_lit("Saca este recorrido del mapa."));
            ImGui::SameLine();
            const std::string t = l.ref + ": " + sign_of(l) + (l.place.empty() ? "" : "  (" + l.place + ")") + (not_official(l) ? std::string("  ·  ") + tr_lit("no oficial") : std::string());
            ImGui::TextUnformatted(fit(t, ImGui::GetContentRegionAvail().x).c_str());
            tip(t.c_str());
            ImGui::PopID();
        }
        if (gone >= 0) s.chosen.erase(s.chosen.begin() + gone);
        ImGui::EndChild();
    }
    s_below = (std::max)(0.f, ImGui::GetCursorPosY() - y0);
}

void step_what() {
    auto& s = is();
    auto& o = s.opt;
    say_dim(tr_lit("Así como está anda bien. Dejá el mouse sobre cada opción para ver qué hace y cuánto pesa."));
    ImGui::SeparatorText(tr_lit("Largo y ancho del mapa"));
    ImGui::Checkbox(tr_lit("Recorrido completo"), &s.whole);
    tip(tr_lit("Genera la línea de punta a punta. Sin marcar, sólo el principio: sirve para probar rápido, porque el tiempo y el tamaño crecen con cada tile."));
    if (!s.whole) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.f);
        ImGui::SliderInt("##tiles", &s.tiles, 4, 150, tr_lit("solo los primeros %d tiles"));
        tip(tr_lit("Cuántos tiles de 300 x 300 m se generan desde la primera parada."));
    }
    ImGui::Checkbox(tr_lit("Sólo las calles del recorrido"), &o.only_route);
    tip(tr_lit("Las que cruzan salen sólo con sus primeros metros. El mapa se genera más rápido y anda con más fps."));
    if (!o.only_route) {
        ImGui::SetNextItemWidth(-1.f);
        ImGui::SliderFloat("##corridor", &o.corridor_m, 60.f, 500.f, tr_lit("calles hasta a %.0f m del recorrido"));
        tip(tr_lit("Qué tan lejos del recorrido llegan las calles y casas. Más ancho se ve más completo, pero tarda más, pesa más y baja los fps."));
    }
    const bool hk = s.cc == "HK" || s.cc == "hk" ||
                    std::any_of(s.chosen.begin(), s.chosen.end(), [](const rg::LineVariant& line) {
                        return line.cc == "HK" || line.cc == "hk" || rg::in_hong_kong(line.lat, line.lon);
                    });
    if (hk) {
        ImGui::Checkbox(tr_lit("Edificios 3D de Hong Kong (los ya guardados en esta PC)"), &o.hk_3d_buildings);
        tip(tr_lit("Usa los modelos 3D de Lands Department ya preparados en esta computadora; las hojas sin modelos usan edificios procedurales."));
        if (o.hk_3d_buildings) {
            // (their credit as the Government asks for it, in its own words)
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", "Source: Government of the Hong Kong Special Administrative Region, Lands Department, Open3Dhk (https://3d.map.gov.hk/).");
            ImGui::PopStyleColor();
            ImGui::Checkbox(tr_lit("Bajar y preparar las hojas 3D que falten"), &o.hk_3d_auto_prepare);
            tip(tr_lit("Ejecuta el preparador Python durante la generación. Descarga el FBX texturado (puede ser grande) y requiere Python, pyproj, Assimp y el índice local. Podés ingresar una clave sólo para esta generación o usar HK_MAP_API_KEY; las hojas preparadas se reutilizan."));
            if (o.hk_3d_auto_prepare) {
                ImGui::SetNextItemWidth(-1.f);
                ImGui::InputTextWithHint("##hk_api_key", tr_lit("Clave de la API (no hace falta si ya está puesta HK_MAP_API_KEY)"), s.hk_api_key,
                                         sizeof(s.hk_api_key), ImGuiInputTextFlags_Password);
                tip(tr_lit("Se usa sólo para esta generación y no se guarda en el mapa ni se muestra en el comando de Python."));
            }
        }
    }
    if (!hk || !o.buildings || !o.hk_3d_buildings || !o.hk_3d_auto_prepare)
        SecureZeroMemory(s.hk_api_key, sizeof(s.hk_api_key));
    ImGui::SeparatorText(tr_lit("Qué lleva"));
    if (ImGui::BeginTable("##what", 2, ImGuiTableFlags_SizingStretchSame)) {
        const auto box = [](const char* t, bool* v, const char* what) {
            ImGui::TableNextColumn();
            ImGui::Checkbox((fit(t, ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - 8.f) + "###" + t).c_str(), v);
            tip((std::string(t) + "\n\n" + what).c_str());
        };
        box(tr_lit("Edificios"), &o.buildings, tr_lit("Los edificios reales de OpenStreetMap, con su forma y altura. Es lo que más pesa en los fps, y lo que hace que se parezca a la ciudad."));
        box(tr_lit("Completar casas donde faltan"), &o.fill_houses, tr_lit("Donde nadie dibujó los edificios, pone casas sobre las calles según la foto satelital."));
        box(tr_lit("Árboles"), &o.trees, tr_lit("Árboles en veredas, plazas y parques. Bajan un poco los fps donde hay muchos."));
        box(tr_lit("Faroles"), &o.lamps, tr_lit("Alumbrado a lo largo de las calles. De noche cada luz cuesta algo de fps."));
        box(tr_lit("Semáforos"), &o.signals, tr_lit("Semáforos que funcionan en los cruces que los tienen, y el tránsito los respeta. Casi no cuestan fps."));
        box(tr_lit("Autos estacionados junto al cordón"), &o.parked, tr_lit("Autos parados donde se puede estacionar. Dan vida a la calle y bajan un poco los fps."));
        box(tr_lit("Cruces según la foto aérea"), &o.aerial_crossings, tr_lit("Las esquinas toman el radio que se ve en la foto. Las calles que se unen y los giros salen de OpenStreetMap."));
        box(tr_lit("Otras líneas que pasan cerca"), &o.nearby_lines, tr_lit("Suma como tránsito las líneas que comparten estas calles, con sus paradas."));
        ImGui::EndTable();
    }
    draw_house_options(o);
    (void)draw_object_list(o, omsi_root_for_merge());
    draw_texture_source(o.textures, omsi_root_for_merge());
    draw_street_paint(o.paint);
    draw_drive_side(o.side);
    draw_spline_pack(omsi_root_for_merge(), o.pack);
    draw_own_pictures(omsi_root_for_merge(), o.walk_picture, o.walk_m, o.rail_picture);
    draw_city_models(omsi_root_for_merge());
    (void)draw_decor(o.decor);
    draw_train_source(omsi_root_for_merge(), o.train, o.tram, o.metro, o.metro_train);
}

// Somewhere on the lines chosen, for what depends on the place.
bool spot_of_map(double& la, double& lo) {
    for (const auto& c : is().chosen)
        if (c.lat != 0 || c.lon != 0) return la = c.lat, lo = c.lon, true;
    return false;
}

void step_map() {
    auto& s = is();
    auto& o = s.opt;
    ImGui::SeparatorText(tr_lit("Nombre"));
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##folder", tr_lit("Carpeta del mapa (ej. Linea 59)"), s.folder, sizeof(s.folder));
    tip(tr_lit("Con este nombre aparece en OMSI y en el editor. Es una carpeta nueva dentro de maps: nunca pisa otro mapa."));
    if (std::error_code ec; s.folder[0] && fs::exists(omsi_root_for_merge() / "maps" / fs::u8path(s.folder) / "feditor_recorrido.txt", ec))
        say(tr_lit("Ese mapa ya existe y lo hizo Feditor: se actualiza en su lugar. Quedan tus cambios, y la versión de ahora se guarda para poder volver."), theme::rgb(theme::warning));
    else draw_map_place(true);
    ImGui::SeparatorText(tr_lit("Fondo y alturas"));
    double la = 0, lo = 0;
    (void)spot_of_map(la, lo);
    ImGui::Checkbox(tr_lit("Guardar la foto satelital"), &o.aerials);
    tip(tr_lit("Guarda la foto aérea de cada tile para verla de fondo en el editor. No se ve al manejar ni cambia los fps, pero ocupa disco y suma tiempo."));
    if (o.aerials) {
        char px[24];
        std::snprintf(px, sizeof(px), "%d px", o.aerial_px);
        const int most = map::aerial_max_px(o.satellite); // (more would only be the same photo enlarged)
        o.aerial_px = (std::min)(o.aerial_px, most);
        ImGui::SetNextItemWidth(110.f);
        if (ImGui::BeginCombo("##px", px)) {
            for (const int n : {1024, 2048, 4096, 8192}) {
                if (n > most) break;
                std::snprintf(px, sizeof(px), "%d px", n);
                if (ImGui::Selectable(px, n == o.aerial_px)) o.aerial_px = n;
            }
            ImGui::EndCombo();
        }
        tip(tr_lit("Tamaño de la foto de cada tile. El doble de px se ve más nítido y ocupa y tarda unas cuatro veces más."));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.f);
        (void)ui::draw_aerial_picker("##photo", o.satellite);
        if (o.aerial_px > 2048) say_dim(tr_lit("Más de 2048 px tarda mucho más y ocupa varios GB en líneas largas."));
    }
    ImGui::SeparatorText(tr_lit("El servicio"));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Bus");
    ImGui::SameLine(60.f);
    ImGui::SetNextItemWidth(-1.f);
    bus_combo("##bus", o.bus);
    draw_ai_source(omsi_root_for_merge(), o.ai_map, o.ai_depot);
    if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) tip(tr_lit("El bus que hace la línea en el horario y en el tránsito. Uno articulado cuesta bastantes más fps. Se puede cambiar después."));
    ImGui::Checkbox(tr_lit("Horarios reales (GTFS)"), &o.real_times);
    tip(tr_lit("Cada línea sale a la hora que publica su empresa, con días hábiles, sábados y domingos. Las que no los tienen usan la frecuencia de abajo."));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
    ImGui::SliderInt("##hw", &o.headway_min, 3, 60, tr_lit("un bus cada %d min"));
    tip(tr_lit("Cada cuánto sale un bus en las líneas sin horario oficial. Más seguido es más tránsito y menos fps."));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.f);
    ImGui::DragIntRange2("##hours", &o.first_hour, &o.last_hour, 0.1f, 0, 24, "%d h", "%d h");
    tip(tr_lit("Primera y última hora con servicio en las líneas sin horario oficial. Arrastrá para cambiarlas."));
    if (pending()) draw_takes();
    ImGui::Spacing();
    say_dim((std::string(tr_lit("Datos: © OpenStreetMap contributors (ODbL) · alturas:")) + " " + map::elevation_provider_label(o.elevation) + " · " + map::satellite_provider_label(o.satellite)).c_str());
}

// The four steps in a row, the ones that can be gone to in colour.
void draw_steps(const std::function<bool(int)>& open) {
    auto& s = is();
    const char* const what[4] = {tr_lit("El país donde anda la línea."), tr_lit("Buscala por número o por nombre y marcala. Pueden ser varias."),
                                 tr_lit("Cuánto del recorrido y qué cosas se ponen."), tr_lit("Nombre del mapa, foto y alturas, bus y horarios. Desde acá se genera.")};
    const float gap = 4.f, w = (ImGui::GetContentRegionAvail().x - gap * 3.f) / 4.f;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, ImGui::GetStyle().ItemSpacing.y));
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        const bool here = i == s.step, can = here || open(i);
        ImGui::PushID(i);
        ImGui::BeginDisabled(!can);
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(here ? ImGuiCol_ButtonActive : ImGuiCol_FrameBg));
        const std::string name = tr_lit(kSteps[i]);
        if (ImGui::Button((fit(name, w - ImGui::GetStyle().FramePadding.x * 2.f) + "###s").c_str(), ImVec2(w, 0.f)) && !here) s.go_to = i;
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        std::string t = name + "\n" + what[i];
        if (!can) t += std::string("\n\n") + missing(i >= 2 ? 1 : 0);
        tip(t.c_str());
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
}

// How long the lines ticked would take, before their streets are known ("" when their length is not known either).
std::string rough_time() {
    const auto& s = is();
    std::map<std::string, std::pair<double, double>> of; // line -> its longest way, its others
    double lat = 45, km = 0, more = 0;
    for (const auto& v : s.chosen) {
        if (v.km <= 0) return {};
        if (v.lat != 0) lat = v.lat;
        auto& [longest, others] = of[v.ref + "|" + v.op + (v.part == 1 ? "|" + v.from : std::string())]; // (a stretch that goes on from another one: streets of its own)
        others += (std::min)(longest, v.km), longest = (std::max)(longest, v.km);
    }
    for (const auto& [line, k] : of) km += k.first, more += k.second;
    const auto w = omsi::rough_work(km, more, lat, s.whole ? 0 : s.tiles, s.opt.aerials || s.opt.aerial_crossings);
    if (w.tiles <= 0) return {};
    const auto t = omsi::gen_time(w, omsi::gen_speed::now(omsi_root_for_merge()));
    char b[240];
    std::snprintf(b, sizeof(b), tr_lit("Va a tardar unos %s, calculado por el largo del recorrido."), omsi::gen_speed::span(t.total()).c_str());
    return b;
}

void draw_window() {
    auto& s = is();
    if (s.step == 1 && missing(0).empty()) tell_finder();
    s.view = s.finder.view();
    run_takes();
    static bool s_named = false; // (a name for the map from the first line ticked, to change if wanted)
    if (s.chosen.empty()) s_named = false;
    else if (!std::exchange(s_named, true) && !s.folder[0]) std::snprintf(s.folder, sizeof(s.folder), "%s", free_folder(s.chosen[0].ref).c_str());
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2((std::min)(760.f, vp->Size.x - 20.f), (std::min)(720.f, vp->Size.y - 40.f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(520.f, 420.f), ImVec2(FLT_MAX, FLT_MAX));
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
    s.go_to = -1;
    if (ready(s.link_job)) read_link(s.link_job.get());
    const auto open = [&](int i) { return i == 0 || (i == 1 ? missing(0).empty() : !s.chosen.empty()); };
    draw_steps(open);
    bool next = false;
    const std::string lacks = missing(s.step);
    const float gap = ImGui::GetStyle().ItemSpacing.y, wide = ImGui::GetContentRegionAvail().x;
    float foot = 34.f + gap * 2.f; // (the buttons stay in sight)
    if (!lacks.empty()) foot += ImGui::CalcTextSize(lacks.c_str(), nullptr, false, wide).y + gap;
    std::error_code there;
    const bool updating = s.folder[0] && fs::exists(omsi_root_for_merge() / "maps" / fs::u8path(s.folder) / "feditor_recorrido.txt", there);
    const std::string takes = s.step == 3 && lacks.empty() && !s.chosen.empty() && !updating ? rough_time() : std::string();
    if (!takes.empty()) foot += ImGui::CalcTextSize(takes.c_str(), nullptr, false, wide).y + gap;
    // (looked at now and then: it reads the map's recipe)
    static fs::path s_join;
    static double s_join_at = -10;
    static bool s_join_ok = false;
    if (const auto live = live_map_dir(); live != s_join || ImGui::GetTime() - s_join_at > 2.0) s_join = live, s_join_at = ImGui::GetTime(), s_join_ok = !live.empty() && rg::extend_problem(live).empty();
    const bool can_join = s.step == 3 && s_join_ok && !p.running && std::any_of(s.chosen.begin(), s.chosen.end(), [](const auto& l) { return !l.rail && !rg::is_place(l); });
    if (can_join) foot += 30.f + gap;
    const char* const kBody[4] = {"##body1", "##body2", "##body3", "##body4"}; // (each step keeps its own scroll)
    ImGui::BeginChild(kBody[s.step], ImVec2(0.f, -foot));
    if (s.step == 0) step_country(next);
    else if (s.step == 1) step_line();
    else if (s.step == 2) step_what();
    else step_map();
    ImGui::EndChild();
    ImGui::Spacing();
    if (!lacks.empty()) say(lacks.c_str(), theme::rgb(theme::warning));
    if (!takes.empty()) say_dim(takes.c_str());
    const int at = s.step;
    const auto wide_of = [](const char* t) { return (std::max)(110.f, ImGui::CalcTextSize(t).x + ImGui::GetStyle().FramePadding.x * 2.f + 8.f); };
    const float back = wide_of(tr_lit("Atrás"));
    ImGui::BeginDisabled(at == 0);
    if (ImGui::Button(tr_lit("Atrás"), ImVec2(back, 34.f))) s.go_to = at - 1;
    ImGui::EndDisabled();
    tip(tr_lit("Vuelve al paso anterior. Lo elegido no se pierde."));
    ImGui::SameLine();
    ImGui::BeginDisabled(!lacks.empty());
    if (at < 3) {
        const float w = wide_of(tr_lit("Siguiente"));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)(0.f, ImGui::GetContentRegionAvail().x - w));
        if (ImGui::Button(tr_lit("Siguiente"), ImVec2(w, 34.f))) next = true;
        ImGui::EndDisabled();
        tip(lacks.empty() ? tr_lit("Pasa al paso siguiente. Todavía no se genera nada.") : lacks.c_str());
        if (next) s.go_to = at + 1;
    } else {
        const auto options = [&] {
            rg::Options go = s.opt;
            go.omsi_root = omsi_root_for_merge();
            go.folder = go.friendly = s.folder;
            go.lines = s.chosen;
            go.max_tiles = s.whole ? 0 : s.tiles;
            if (go.last_hour <= go.first_hour) go.last_hour = go.first_hour + 1;
            return go;
        };
        if (can_join) { // the lines on the map that is open, in place of one of their own
            if (ImGui::Button(tr_lit("Sumar al mapa abierto, sin tocar lo que ya tiene"), ImVec2(-1.f, 30.f))) ImGui::OpenPopup("##join_line");
            if (ImGui::BeginPopupModal("##join_line", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::Text("%s: %s", tr_lit("Mapa abierto"), omsi::path_utf8(live_map_dir().filename()).c_str());
                ImGui::PushTextWrapPos(460.f);
                ImGui::TextUnformatted(tr_lit("Se agregan los tiles que le falten a la línea, con sus calles y paradas, y sus viajes y horarios. Los tiles que ya tenés quedan como están: ahí usa las calles y paradas que haya."));
                ImGui::TextDisabled("%s", tr_lit("Antes se guarda un punto de restauración. Guardá el mapa antes de empezar: la línea se une a lo que está guardado."));
                ImGui::PopTextWrapPos();
                if (ImGui::Button(tr_lit("Sí, sumar"))) {
                    rg::ExtendRequest q;
                    q.omsi_root = omsi_root_for_merge(), q.map_dir = live_map_dir();
                    q.lines = s.chosen, q.gtfs_zip = s.opt.gtfs_zip;
                    q.most = s.whole ? 0 : s.tiles;
                    s.strip_closed = false;
                    (void)rg::start_extension(rg::global_job(), std::move(q));
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(tr_lit("Cancelar"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }
        const char* label = updating ? tr_lit("Actualizar este mapa") : tr_lit("Generar sin ver");
        const float quick = wide_of(label);
        if (ImGui::Button(label, ImVec2(quick, 34.f)) && !s.chosen.empty()) start_job(options());
        tip(lacks.empty() ? tr_lit("Empieza ya, de fondo: podés seguir usando el editor y entrar al mapa mientras se completa.") : lacks.c_str());
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Ver recorrido y generar"), ImVec2(-1.f, 34.f)) && !s.chosen.empty()) open_route_preview(options(), start_job);
        ImGui::EndDisabled();
        tip(lacks.empty() ? tr_lit("Muestra en pantalla completa las calles que se van a generar, para sumar o sacar antes de empezar.") : lacks.c_str());
    }
    ImGui::End();
    if (s.go_to >= 0) {
        if (s.go_to <= 1 && s.go_to != s.step) s.type_here = true;
        s.step = s.go_to;
    }
}

} // namespace

// What was cut by closing the program or by a power cut: offered once, until it is answered.
static void draw_cut_jobs() {
    static std::vector<rg::CutJob> s_cut;
    static std::string s_why;
    static bool s_looked = false, s_later = false, s_was = false;
    const bool busy = rg::global_job().running();
    if (s_was && !busy) s_looked = false; // (the one gone on with may have failed)
    s_was = busy;
    if (busy || s_later) return;
    if (!s_looked && !omsi_root_for_merge().empty()) s_looked = true, s_cut = rg::cut_jobs(omsi_root_for_merge());
    if (s_cut.empty()) return;
    const auto c = s_cut.front();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y - 46.f), ImGuiCond_Appearing, ImVec2(0.5f, 1.f));
    if (ImGui::Begin((std::string(tr_lit("Quedó un mapa a medias")) + "###feditor_cut").c_str(), nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::PushTextWrapPos(430.f);
        char b[400];
        std::snprintf(b, sizeof(b), c.kind == rg::CutJob::extend ? tr_lit("Se cortó la ampliación de %s. El mapa está como antes de ampliarlo.") : c.kind == rg::CutJob::update ? tr_lit("Se cortó la actualización de %s. El mapa está como antes de actualizarlo.") : tr_lit("Se cortó la generación de %s."),
                      (c.friendly.empty() ? c.folder : c.friendly).c_str());
        ImGui::TextUnformatted(b);
        ImGui::TextDisabled("%s", tr_lit("Al seguir se usa lo que ya se había bajado y los cruces ya resueltos; los tiles se hacen de nuevo."));
        if (!s_why.empty()) ImGui::TextColored(theme::rgb(theme::danger), "%s", s_why.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button(tr_lit("Seguir generando"))) {
            s_why = rg::resume_cut(rg::global_job(), omsi_root_for_merge(), c);
            if (s_why.empty()) is().strip_closed = false, s_cut.erase(s_cut.begin());
        }
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Más tarde"))) s_later = true;
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("No seguir"))) rg::forget_cut(c), s_cut.erase(s_cut.begin()), s_why.clear();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("No se vuelve a preguntar. Lo que hay en el disco queda como está."));
    }
    ImGui::End();
}

bool route_bus_combo(const char* id, std::string& bus) { return bus_combo(id, bus); }

void open_place_preview(const std::string& folder, const std::string& friendly, double lat, double lon, int around) {
    rg::keep_answers_in(omsi_root_for_merge() / ".feditor" / "osm" / "busquedas");
    rg::Options go = is().opt;
    go.omsi_root = omsi_root_for_merge();
    go.folder = folder;
    go.friendly = friendly.empty() ? folder : friendly;
    rg::LineVariant v;
    v.name = go.friendly;
    v.lat = lat, v.lon = lon, v.around = around;
    go.lines = {v};
    go.gtfs_more = files_here();
    go.only_route = false;
    go.corridor_m = static_cast<float>(around);
    go.max_tiles = 0;
    open_route_preview(go, start_job);
}

void set_route_import_folder(const std::string& folder) { std::snprintf(is().folder, sizeof(is().folder), "%s", folder.c_str()); }

void open_route_import() {
    rg::keep_answers_in(omsi_root_for_merge() / ".feditor" / "osm" / "busquedas");
    auto& s = is();
    s.finder.start(gtfs_cache());
    if (s.home.empty()) s.home = rg::home_country();
    s.open = s.focus = s.type_here = true;
}

void open_route_import_line(const std::string& line) {
    open_route_import();
    auto& s = is();
    if (line.empty()) return;
    std::snprintf(s.line, sizeof(s.line), "%s", line.c_str());
    s.zone.clear(), s.link_said.clear();
}

bool start_shared_map(rg::Options o, const std::string& title) {
    if (rg::global_job().running()) return false;
    const auto& own = is().opt; // (what runs on its rails and where the cars of the kerbs come from: as the user has it)
    o.train = own.train, o.tram = own.tram, o.metro_train = own.metro_train, o.vehicle_pack = own.vehicle_pack;
    std::string name;
    for (const char c : title) name += static_cast<unsigned char>(c) < 32 || std::strchr("<>:\"/\\|?*", c) ? ' ' : c;
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
    if (const auto b = name.find_first_not_of(' '); b) name.erase(0, b);
    if (name.size() > 60) { // (long paths: the game opens no file past 259 characters)
        std::size_t n = 60;
        while (n > 0 && (static_cast<unsigned char>(name[n]) & 0xC0) == 0x80) --n;
        name.resize(n);
        while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
    }
    if (name.empty()) name = "Workshop";
    const std::string base = "Workshop - " + name; // (never the folder of a map of one's own)
    o.folder = base;
    for (int k = 2; fs::exists(omsi_root_for_merge() / "maps" / omsi::utf8_to_wide(o.folder)); ++k) o.folder = base + " (" + std::to_string(k) + ")";
    o.friendly = title;
    start_job(o);
    return rg::global_job().running();
}

void draw_route_import() {
    auto& s = is();
    if (!s.open) SecureZeroMemory(s.hk_api_key, sizeof(s.hk_api_key));
    // a map was made, updated or extended (not a zone of the terrain tab): the thank-you of news_window.inc.cpp
    static bool s_ran = false;
    if (const auto q = rg::global_job().snapshot(); q.running) s_ran = true;
    else if (s_ran) {
        s_ran = false;
        if (q.done && !rg::last_was_zone()) (s_thanks ? omsi::ui::g_support_again : omsi::ui::g_map_thanks) = true;
        s_thanks = false;
    }
    draw_cut_jobs();
    if (s.open) {
        draw_window();
        return;
    }
    const auto p = rg::global_job().snapshot();
    if ((!p.running && !p.done && !p.failed) || s.strip_closed) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y - 46.f), ImGuiCond_Appearing, ImVec2(0.5f, 1.f));
    bool keep = true;
    if (ImGui::Begin((std::string(rg::last_was_update() ? tr_lit("Actualizando el mapa") : rg::last_was_zone() ? tr_lit("Generando la zona") : rg::last_was_extension() ? tr_lit("Ampliando el mapa") : tr_lit("Generando el mapa de la línea")) + "###feditor_route_strip").c_str(), &keep,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing))
        draw_progress(p, true);
    ImGui::End();
    if (!keep) s.strip_closed = true;
}

} // namespace omsi::ui::map_hub
