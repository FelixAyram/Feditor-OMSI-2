// "Mapa desde una línea de colectivo": search a line (OpenStreetMap or a city's GTFS file), choose its directions and
// what to generate, and follow the generation, which goes on in the background with the editor in use.
#include "omsi/map_create.hpp"
#include "omsi/map_tile_editor.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/route_map_gen.hpp"
#include "omsi/utf8_win32.hpp"
#include "routegen/extend.hpp"
#include "routegen/osm_data.hpp"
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
#include <cmath>
#include <cstdio>
#include <future>
#include <map>
#include <set>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using i18n::tr_lit;

namespace {

struct Cities { // what the name typed may mean
    std::string text;
    std::vector<rg::CityHit> hits;
};
struct Found {
    std::vector<rg::LineVariant> lines;
    std::string error;
    Cities cities;
    bool placed = false; // lat, lon: where these lines are
    double lat = 0, lon = 0;
};
// The lines found, by town, company and number.
struct Group {
    std::string key, title;
    int rank = 9; // rg::line_rank
    std::vector<std::size_t> at; // in Found::lines
};
struct ImportState {
    bool open = false, focus = false;
    int source = 0; // 0 all there is for the city, 1 a GTFS file of one's own, 2 one agency's
    char city[96]{}, line[64]{};
    char folder[128]{};
    fs::path gtfs;
    Cities cities;   // of the city's name as it was last looked up
    int city_at = 0; // the one meant
    rg::CityHit gtfs_city; // the city the agency's file was looked for in (no name: a file of one's own)
    std::future<Found> search;
    std::shared_ptr<rg::Sweep> sweep; // of the search under way
    int sweep_seen = 0;
    Found found;
    std::vector<Group> groups;
    std::string found_line; // what was typed for it
    char filter[64]{};
    bool far_away = false; // one of the last ones ticked is in another city than those chosen before
    std::map<std::string, std::pair<double, double>> where; // of the lines chosen (see key_of)
    std::vector<rg::LineVariant> chosen; // the ways the map gets, of one line or several
    [[nodiscard]] int chosen_at(const rg::LineVariant& v) const {
        for (std::size_t i = 0; i < chosen.size(); ++i)
            if (chosen[i].osm_id == v.osm_id && chosen[i].gtfs_shape == v.gtfs_shape && chosen[i].gtfs_zip == v.gtfs_zip) return static_cast<int>(i);
        return -1;
    }
    static std::string key_of(const rg::LineVariant& v) { return std::to_string(v.osm_id) + "|" + v.gtfs_shape; }
    void choose(const rg::LineVariant& v, bool on) {
        const int at = chosen_at(v);
        if (on && at < 0) {
            if (found.placed) { // (one map for two cities would be all the land between them)
                for (const auto& c : chosen)
                    if (const auto w = where.find(key_of(c)); w != where.end()) {
                        const double y = (w->second.first - found.lat) * 111.2, x = (w->second.second - found.lon) * 111.2 * std::cos(found.lat * 0.0174533);
                        if (std::hypot(x, y) > 150.0) {
                            far_away = true;
                            return;
                        }
                    }
                where[key_of(v)] = {found.lat, found.lon};
            }
            far_away = false;
            chosen.push_back(v);
        } else if (!on && at >= 0) {
            far_away = false;
            chosen.erase(chosen.begin() + at);
        }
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
        Cities cities;
    };
    std::future<Feeds> feeds_job;
    Feeds feeds;
    bool feeds_done = false;
    std::future<std::pair<fs::path, std::string>> get_job;
    std::atomic<std::uint64_t> got{0};
    std::atomic<bool> stop_get{false};
    std::string get_name, get_error;
    rg::CityHit get_city;
    ~ImportState() {
        stop_get = true;
        if (sweep) sweep->stop = true;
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

// What its sign says, where the agency gives it ("Ramal 4 - Est. Adrogue"); else from where to where.
std::string sign_of(const rg::LineVariant& l) {
    const auto k = l.osm_id ? std::string::npos : l.name.find(" -> ");
    return k == std::string::npos || k + 4 >= l.name.size() ? ends_of(l) : l.name.substr(k + 4);
}

// (on a worker) the places the name means; the ones known are not asked for again
Cities look_up(Cities known, const std::string& text, std::string& err) {
    if (known.text == text && !known.hits.empty()) return known;
    return {text, rg::find_cities(text, err)};
}

// Which "Córdoba"? True when another one was chosen.
bool city_combo() {
    auto& s = is();
    if (s.cities.hits.size() < 2 || s.cities.text != s.city) return false;
    bool changed = false;
    s.city_at = (std::clamp)(s.city_at, 0, static_cast<int>(s.cities.hits.size()) - 1);
    ImGui::SetNextItemWidth(300.f);
    if (ImGui::BeginCombo("##which", s.cities.hits[static_cast<std::size_t>(s.city_at)].name.c_str())) {
        for (int i = 0; i < static_cast<int>(s.cities.hits.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(s.cities.hits[static_cast<std::size_t>(i)].name.c_str(), i == s.city_at) && i != s.city_at) s.city_at = i, changed = true;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", tr_lit("Hay varias ciudades con ese nombre"));
    return changed;
}

void group_found(bool pick) {
    auto& s = is();
    s.groups.clear();
    for (std::size_t i = 0; i < s.found.lines.size(); ++i) {
        const auto& l = s.found.lines[i];
        const std::string who = l.op.empty() ? l.network : l.op;
        const std::string key = lower(l.place + "|" + who + "|" + l.ref);
        auto g = std::find_if(s.groups.begin(), s.groups.end(), [&](const Group& q) { return q.key == key; });
        if (g == s.groups.end()) {
            Group n;
            n.key = key;
            for (const auto& t : {l.ref, who, l.place, l.gtfs_zip.empty() ? std::string("OpenStreetMap") : std::string()})
                if (!t.empty()) n.title += (n.title.empty() ? "" : "  ·  ") + t;
            s.groups.push_back(std::move(n));
            g = s.groups.end() - 1;
        }
        g->rank = (std::min)(g->rank, rg::line_rank(l, s.found_line));
        g->at.push_back(i);
    }
    std::stable_sort(s.groups.begin(), s.groups.end(), [](const Group& a, const Group& b) { return a.rank < b.rank; });
    if (s.groups.empty() || !pick) return;
    // there and back of the line itself; where several fit as well, the user says which
    const auto& g = s.groups[0];
    if (s.groups.size() > 1 && s.groups[1].rank == g.rank) return;
    const auto& a = s.found.lines[g.at[0]];
    s.choose(a, true);
    std::size_t back = g.at.size() == 2 ? g.at[1] : 0;
    for (std::size_t k = 1; k < g.at.size() && !back; ++k) {
        const auto& b = s.found.lines[g.at[k]];
        if (!a.from.empty() && lower(a.from) == lower(b.to) && lower(a.to) == lower(b.from)) back = g.at[k];
    }
    if (back) s.choose(s.found.lines[back], true);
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
    if (ready(s.feeds_job)) {
        s.feeds = s.feeds_job.get();
        s.feeds_done = true;
        if (s.feeds.cities.text != s.cities.text) s.city_at = 0;
        if (!s.feeds.cities.hits.empty()) s.cities = s.feeds.cities;
    }
    if (ready(s.get_job)) {
        auto r = s.get_job.get();
        s.get_error = r.second;
        if (!r.first.empty()) s.gtfs = r.first, s.gtfs_city = s.get_city, s.source = 2;
    }
    const bool busy = s.feeds_job.valid();
    bool again = false;
    ImGui::SetNextItemWidth(300.f);
    const bool enter = ImGui::InputTextWithHint("##city", tr_lit("Ciudad (ej. Buenos Aires)"), s.city, sizeof(s.city), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    ImGui::BeginDisabled(busy || s.city[0] == '\0');
    if (ImGui::Button(busy ? tr_lit("Buscando...") : tr_lit("Buscar empresas"), ImVec2(-1.f, 0.f)) || (enter && !busy && s.city[0])) again = true;
    ImGui::EndDisabled();
    ImGui::BeginDisabled(busy);
    again |= city_combo();
    ImGui::EndDisabled();
    if (again && !busy) {
        s.feeds = {};
        s.feeds_done = false;
        s.feeds_job = std::async(std::launch::async, [city = std::string(s.city), known = s.cities, at = s.city_at, dir = gtfs_cache()] {
            ImportState::Feeds f;
            f.cities = look_up(known, city, f.error);
            const std::size_t k = f.cities.text == known.text ? static_cast<std::size_t>(at) : 0;
            if (k < f.cities.hits.size()) f.v = rg::find_feeds(f.cities.hits[k], dir, f.error);
            return f;
        });
    }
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
                s.get_city = s.city_at < static_cast<int>(s.feeds.cities.hits.size()) && s.cities.text == s.feeds.cities.text
                                 ? s.feeds.cities.hits[static_cast<std::size_t>(s.city_at)]
                                 : rg::CityHit{};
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
    ImGui::TextWrapped(tr_lit("Los horarios de este mapa nombran mal el tile de %d tramos y paradas (error de una versión anterior): ahí el tráfico con horario no encuentra su carril."), s_wrong);
    ImGui::PopStyleColor();
    ImGui::BeginDisabled(busy);
    if (ImGui::Button(tr_lit("Corregir los horarios"), ImVec2(-1.f, 30.f))) ImGui::OpenPopup("##fix_tiles");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("##fix_tiles", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr_lit("¿Corregir los horarios de este mapa?"));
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

void start_job(const rg::Options& go) {
    is().strip_closed = false;
    rg::global_job().start(go);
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

void draw_window() {
    auto& s = is();
    if (ready(s.search)) {
        s.found = s.search.get();
        s.filter[0] = '\0';
        if (!s.found.cities.hits.empty()) {
            if (s.found.cities.text != s.cities.text) s.city_at = 0;
            s.cities = s.found.cities;
        }
        group_found(true);
        s.searched = true;
        s.sweep.reset();
        if (!s.found.lines.empty() && !s.folder[0]) { // a name for the map, to change if wanted
            std::string n = "Linea " + std::string(s.line), base = n;
            for (int k = 2; fs::exists(omsi_root_for_merge() / "maps" / omsi::utf8_to_wide(n)) && k < 50; ++k) n = base + " (" + std::to_string(k) + ")";
            std::snprintf(s.folder, sizeof(s.folder), "%s", n.c_str());
        }
    }
    if (s.sweep) { // what has been found so far
        std::lock_guard<std::mutex> lk(s.sweep->mu);
        if (s.sweep->version != s.sweep_seen) {
            s.sweep_seen = s.sweep->version;
            s.found.lines = s.sweep->lines;
            group_found(false);
        }
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(720.f, (std::min)(860.f, vp->Size.y - 40.f)), ImGuiCond_Appearing);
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
    const float foot = 34.f + ImGui::GetStyle().ItemSpacing.y * 2.f; // (the buttons stay in sight)
    ImGui::BeginChild("##body", ImVec2(0.f, -foot));
    if (!live_map_dir().empty() && ImGui::CollapsingHeader(tr_lit("Ampliar el mapa abierto"))) draw_extend(p.running);
    ImGui::BeginDisabled(p.running);
    ImGui::SeparatorText(tr_lit("1. La línea"));
    ImGui::RadioButton(tr_lit("Buscar en todos lados"), &s.source, 0);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr_lit("Baja los datos oficiales (GTFS) de todas las empresas de esa ciudad y mira también en OpenStreetMap."));
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("Elegir la empresa"), &s.source, 2);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr_lit("Los recorridos y paradas oficiales (GTFS) que cada empresa le entrega a Google Maps, de miles de ciudades."));
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("Archivo GTFS (.zip)"), &s.source, 1);
    if (s.source == 2) draw_feeds();
    if (s.source == 0) {
        ImGui::SetNextItemWidth(300.f);
        ImGui::InputTextWithHint("##city", tr_lit("Ciudad (ej. Buenos Aires)"), s.city, sizeof(s.city));
        if (ImGui::IsItemDeactivatedAfterEdit() && !s.line[0]) ImGui::SetKeyboardFocusHere();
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
            if (GetOpenFileNameW(&o)) s.gtfs = file, s.gtfs_city = {}, s.get_name.clear();
        }
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(140.f);
    const bool enter = ImGui::InputTextWithHint("##line", tr_lit("Línea (ej. 59)"), s.line, sizeof(s.line), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool busy = s.search.valid();
    // (without a city there would be an "8A" of every country)
    const bool pasted = rg::pasted_relation(s.city) > 0 || rg::pasted_relation(s.line) > 0;
    const bool no_city = s.source == 0 && s.city[0] == '\0' && !pasted;
    const bool can = !busy && (s.source == 0 ? pasted || (s.line[0] && !no_city) : s.line[0] && !s.gtfs.empty());
    ImGui::BeginDisabled(!can);
    bool go_search = ImGui::Button(busy ? tr_lit("Buscando...") : tr_lit("Buscar"), ImVec2(-1.f, 0.f)) || (enter && can);
    ImGui::EndDisabled();
    if (s.sweep) {
        std::string now;
        int done = 0, total = 0;
        {
            std::lock_guard<std::mutex> lk(s.sweep->mu);
            now = s.sweep->now, done = s.sweep->done, total = s.sweep->total;
        }
        if (ImGui::SmallButton((std::string(tr_lit("Detener")) + "##sweep").c_str())) s.sweep->stop = true;
        ImGui::SameLine();
        ImGui::TextDisabled(tr_lit("Fuentes revisadas: %d de %d"), done, total);
        if (!now.empty()) ImGui::SameLine(), ImGui::TextDisabled("· %s", now.c_str());
    }
    if (no_city && s.line[0]) ImGui::TextDisabled("%s", tr_lit("Escribí también la ciudad: el mismo número existe en muchos lugares."));
    if (s.source == 0) {
        ImGui::BeginDisabled(busy);
        go_search |= city_combo() && can;
        ImGui::EndDisabled();
    }
    if (go_search) {
        s.found = {};
        s.groups.clear();
        s.searched = false;
        s.far_away = false;
        s.found_line = s.line;
        s.sweep = s.source == 0 && !pasted ? std::make_shared<rg::Sweep>() : nullptr;
        s.sweep_seen = 0;
        s.search = std::async(std::launch::async, [sweep = s.sweep, cache = gtfs_cache(), src = s.source, city = std::string(s.city), line = std::string(s.line), zip = s.gtfs, of = s.gtfs_city, known = s.cities,
                                                   at = s.city_at, pasted] {
            Found f;
            if (src) {
                f.lines = rg::search_gtfs(zip, line, of.name.empty() ? nullptr : &of, f.error);
                return f;
            }
            if (pasted) {
                f.lines = rg::search_lines(city, line, f.error);
                return f;
            }
            f.cities = look_up(known, city, f.error);
            const std::size_t k = f.cities.text == known.text ? static_cast<std::size_t>(at) : 0;
            if (k >= f.cities.hits.size()) return f;
            const auto& c = f.cities.hits[k];
            f.placed = true, f.lat = c.lat, f.lon = c.lon;
            rg::search_everywhere(c, line, cache, sweep);
            std::lock_guard<std::mutex> lk(sweep->mu);
            f.lines = sweep->lines;
            if (f.lines.empty()) f.error = sweep->error;
            return f;
        });
    }
    if (s.searched && s.found.lines.empty())
        ImGui::TextColored(theme::rgb(theme::warning), "%s", s.found.error.empty() ? tr_lit("No encontré esa línea") : s.found.error.c_str());
    if (!s.found.lines.empty()) {
        const auto row_text = [](const rg::LineVariant& l) { return l.ref + "  " + sign_of(l); };
        if (s.found.lines.size() > 8) {
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputTextWithHint("##filter", tr_lit("Filtrar: ramal, empresa, barrio..."), s.filter, sizeof(s.filter));
        }
        const std::string nd = lower(s.filter);
        const float h = (std::min)(260.f, 16.f + ImGui::GetFrameHeightWithSpacing() * static_cast<float>(s.found.lines.size() * 2 + s.groups.size()));
        ImGui::BeginChild("##dirs", ImVec2(0.f, h), ImGuiChildFlags_Borders);
        for (std::size_t gi = 0; gi < s.groups.size(); ++gi) {
            const auto& g = s.groups[gi];
            std::vector<std::size_t> show;
            for (const std::size_t i : g.at)
                if (nd.empty() || lower(g.title + " " + row_text(s.found.lines[i]) + " " + ends_of(s.found.lines[i]) + " " + s.found.lines[i].name).find(nd) != std::string::npos) show.push_back(i);
            if (show.empty()) continue;
            // (the ones that fit best are open)
            if (!nd.empty()) ImGui::SetNextItemOpen(true);
            else ImGui::SetNextItemOpen(gi == 0 || (g.rank == s.groups[0].rank && s.groups.size() <= 6), ImGuiCond_Appearing);
            ImGui::PushID(g.key.c_str());
            if (ImGui::CollapsingHeader(g.title.c_str())) {
                for (const std::size_t i : show) {
                    const auto& l = s.found.lines[i];
                    bool on = s.chosen_at(l) >= 0;
                    ImGui::PushID(static_cast<int>(i));
                    if (ImGui::Checkbox(row_text(l).c_str(), &on)) s.choose(l, on);
                    if (!l.name.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", l.name.c_str());
                    char more[64]{};
                    int n = 0;
                    if (l.km > 0) n = std::snprintf(more, sizeof(more), "%.1f km", l.km);
                    if (l.stops > 0) {
                        if (n > 0) n += std::snprintf(more + n, sizeof(more) - static_cast<std::size_t>(n), "  ·  ");
                        std::snprintf(more + n, sizeof(more) - static_cast<std::size_t>(n), tr_lit("%d paradas"), l.stops);
                    }
                    if (more[0]) {
                        ImGui::SameLine();
                        ImGui::TextDisabled("%s", more);
                    }
                    if (const auto way = ends_of(l); way != sign_of(l)) {
                        ImGui::Indent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
                        ImGui::TextDisabled("%s", way.c_str());
                        ImGui::Unindent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
                    }
                    ImGui::PopID();
                }
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::TextDisabled("%s", tr_lit("Marcá la ida y la vuelta de un mismo ramal."));
    }
    if (s.far_away)
        ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Esa línea es de otra ciudad, a más de 150 km de las elegidas: sacá primero las otras."));
    if (!s.chosen.empty()) {
        ImGui::Text(tr_lit("El mapa lleva %d recorridos:"), static_cast<int>(s.chosen.size()));
        int gone = -1;
        for (std::size_t i = 0; i < s.chosen.size(); ++i) {
            const auto& l = s.chosen[i];
            ImGui::PushID(1000 + static_cast<int>(i));
            if (ImGui::SmallButton("x")) gone = static_cast<int>(i);
            ImGui::SameLine();
            ImGui::TextUnformatted((l.ref + ": " + sign_of(l)).c_str());
            if (!l.place.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("(%s)", l.place.c_str());
            }
            ImGui::PopID();
        }
        if (gone >= 0) s.chosen.erase(s.chosen.begin() + gone);
        ImGui::TextDisabled("%s", tr_lit("Para sumar otra línea, buscala arriba: las ya elegidas quedan. Se pueden manejar todas."));
    }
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
        ImGui::SetNextItemWidth(330.f);
        if (ImGui::BeginCombo(tr_lit("Foto"), map::satellite_provider_label(o.satellite))) {
            for (const auto& p : map::aerial_sources())
                if (p.whole_maps && ImGui::Selectable(map::satellite_provider_label(p.id), p.id == o.satellite)) o.satellite = p.id;
            ImGui::EndCombo();
        }
        const int most = map::aerial_max_px(o.satellite); // (more would only be the same photo enlarged)
        o.aerial_px = (std::min)(o.aerial_px, most);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110.f);
        char px[24];
        std::snprintf(px, sizeof(px), "%d px", o.aerial_px);
        if (ImGui::BeginCombo("##px", px)) {
            for (const int n : {1024, 2048, 4096, 8192}) {
                if (n > most) break;
                std::snprintf(px, sizeof(px), "%d px", n);
                if (ImGui::Selectable(px, n == o.aerial_px)) o.aerial_px = n;
            }
            ImGui::EndCombo();
        }
        const auto* src = map::aerial_source(o.satellite);
        if (src && src->unofficial)
            ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Acceso no oficial: los términos de su dueño no lo permiten. Usalo bajo tu responsabilidad."));
        if (src && src->key != map::AerialKey::None) {
            static map::SatelliteProvider s_of{};
            static double s_at = -10.0; // (the key is read from its file: once a second)
            static bool s_has = false;
            if (s_of != o.satellite || ImGui::GetTime() - s_at > 1.0) s_of = o.satellite, s_at = ImGui::GetTime(), s_has = !map::aerial_key_saved(o.satellite).empty();
            if (!s_has) ImGui::TextColored(theme::rgb(theme::danger), "%s", tr_lit("Falta la clave: sin ella el mapa sale sin fotos. Se carga en la página Tile, Origen geografico y mapas."));
        }
        if (o.aerial_px > 2048) ImGui::TextDisabled("%s", tr_lit("Más de 2048 px tarda mucho más y ocupa varios GB en líneas largas."));
    }
    ImGui::SeparatorText(tr_lit("3. El servicio"));
    ImGui::SetNextItemWidth(-60.f);
    bus_combo("Bus", o.bus);
    ImGui::Checkbox(tr_lit("Horarios reales (GTFS)"), &o.real_times);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Cada línea sale a la hora que publica su empresa, con días hábiles, sábados y domingos. Las que no los tienen usan la frecuencia de abajo."));
    ImGui::SetNextItemWidth(280.f);
    ImGui::SliderInt("##hw", &o.headway_min, 3, 60, tr_lit("un bus cada %d min"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(200.f);
    ImGui::DragIntRange2("##hours", &o.first_hour, &o.last_hour, 0.1f, 0, 24, "%d h", "%d h");
    const auto why = map::invalid_map_folder_reason(omsi_root_for_merge(), s.folder);
    const bool any = !s.chosen.empty();
    if (!why.empty() && s.folder[0]) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit(why.c_str()));
    ImGui::EndDisabled();
    ImGui::TextDisabled("%s", (std::string(tr_lit("Datos: © OpenStreetMap contributors (ODbL) · alturas: Terrain Tiles (AWS)")) + " · " + map::satellite_provider_label(o.satellite)).c_str());
    if (!live_map_dir().empty() && ImGui::CollapsingHeader(tr_lit("Cambiar el bus de las líneas del mapa abierto"))) {
        static std::string s_bus = "Vehicles\\MAN_NL_NG\\MAN_EN92_main.bus";
        ImGui::SetNextItemWidth(-120.f);
        bus_combo("##openbus", s_bus);
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Aplicar"), ImVec2(-1.f, 0.f))) request_set_bus(s_bus);
    }
    ImGui::EndChild();
    ImGui::Spacing();
    ImGui::BeginDisabled(p.running || !any || !why.empty());
    const auto options = [&] {
        rg::Options go = o;
        go.omsi_root = omsi_root_for_merge();
        go.folder = go.friendly = s.folder;
        go.lines = s.chosen;
        go.max_tiles = s.whole ? 0 : s.tiles;
        if (go.last_hour <= go.first_hour) go.last_hour = go.first_hour + 1;
        return go;
    };
    const float quick = ImGui::CalcTextSize(tr_lit("Generar sin ver")).x + ImGui::GetStyle().FramePadding.x * 2.f + 8.f;
    if (ImGui::Button(tr_lit("Ver recorrido y generar"), ImVec2(-quick - ImGui::GetStyle().ItemSpacing.x, 34.f))) open_route_preview(options(), start_job);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr_lit("Muestra en pantalla completa las calles que se van a generar, para sumar o sacar antes de empezar."));
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Generar sin ver"), ImVec2(-1.f, 34.f))) start_job(options());
    ImGui::EndDisabled();
    ImGui::End();
}

} // namespace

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
