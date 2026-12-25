// "Mapa desde una línea de colectivo", in four steps: search a line (by its city, by its number alone in the whole world,
// or both), choose it, what to generate, and the map's name, photo, heights and service. The generation goes on in the
// background with the editor in use.
#include "omsi/geo_providers.hpp"
#include "ui/house_options.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_tile_editor.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/route_map_gen.hpp"
#include "omsi/utf8_win32.hpp"
#include "routegen/extend.hpp"
#include "routegen/osm_data.hpp"
#include "ui/i18n.hpp"
#include "ui/map_hub.hpp"
#include "ui/texture_options.hpp"
#include "routegen/zone.hpp"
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
    std::string key, title, place;
    std::string text; // all of it in small letters, for the filter
    int rank = 9; // rg::line_rank
    int number = 0;
    std::vector<std::size_t> at; // in Found::lines
};
struct ImportState {
    bool open = false, focus = false;
    int step = 0, go_to = -1;
    int source = 0; // 0 all there is for the city (or the number), 1 a GTFS file of one's own, 2 one agency's, 3 a relation, 4 Buenos Aires' whole list
    char city[96]{}, line[64]{}, relation[160]{};
    std::string cc;    // only in this country ("" any)
    std::string asked; // what was searched last (see asked_for)
    bool world = false;        // that was a number alone
    bool pasted = false;       // that was one relation
    bool search_again = false; // as soon as the one under way ends
    std::map<std::string, int> countries; // of the lines found: how many in each
    std::string only_cc;                  // the one shown
    // a line of the world's list: OpenStreetMap's ways of it, and the official ones once found
    struct Pick {
        std::vector<rg::LineVariant> osm, got;
        std::shared_ptr<rg::Sweep> sweep = std::make_shared<rg::Sweep>();
        std::future<std::vector<rg::LineVariant>> job;
        int state = 0; // 0 waiting, 1 looking, 2 found, 3 not there
        bool dropped = false;
    };
    std::vector<std::shared_ptr<Pick>> picks;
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
    std::string open_key; // the line whose ways are shown one by one (with the city's whole list)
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
            const bool own = v.lat != 0 || v.lon != 0;
            const double la = own ? v.lat : found.lat, lo = own ? v.lon : found.lon;
            if (own || found.placed) { // (one map for two cities would be all the land between them)
                for (const auto& c : chosen)
                    if (const auto w = where.find(key_of(c)); w != where.end()) {
                        const double y = (w->second.first - la) * 111.2, x = (w->second.second - lo) * 111.2 * std::cos(la * 0.0174533);
                        if (std::hypot(x, y) > 150.0) {
                            far_away = true;
                            return;
                        }
                    }
                where[key_of(v)] = {la, lo};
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
        for (auto& p : picks) p->sweep->stop = true;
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
Cities look_up(Cities known, const std::string& city, const std::string& cc, std::string& err) {
    const std::string text = city + "|" + cc;
    if (known.text == text && !known.hits.empty()) return known;
    return {text, rg::find_cities(city, err, cc)};
}

// Which "Córdoba"? True when another one was chosen.
bool city_combo() {
    auto& s = is();
    if (s.cities.hits.size() < 2 || s.cities.text != std::string(s.city) + "|" + s.cc) return false;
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
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Elegí la ciudad que querés: se busca de nuevo en ésa."));
    ImGui::SameLine();
    ImGui::TextDisabled("%s", tr_lit("Hay varias ciudades con ese nombre"));
    return changed;
}

// The way there of a line and, where it is known, the way back.
std::vector<std::size_t> there_and_back(const Group& g) {
    const auto& lines = is().found.lines;
    const auto& a = lines[g.at[0]];
    if (g.at.size() == 2) return g.at;
    for (std::size_t k = 1; k < g.at.size(); ++k) {
        const auto& b = lines[g.at[k]];
        if (!a.from.empty() && lower(a.from) == lower(b.to) && lower(a.to) == lower(b.from)) return {g.at[0], g.at[k]};
    }
    return {g.at[0]};
}

void group_found(bool pick) {
    auto& s = is();
    const bool all = s.found_line.empty();
    s.groups.clear();
    s.countries.clear();
    std::map<std::string, std::vector<std::size_t>> with; // company and number -> its groups
    for (std::size_t i = 0; i < s.found.lines.size(); ++i) {
        const auto& l = s.found.lines[i];
        const std::string who = l.op.empty() ? l.network : l.op;
        const std::string base = lower(who + "|" + l.ref + (s.world ? std::string() : "|" + l.place));
        auto& at = with[base];
        // (in the world's list, there and back of a line may be nearer to different towns: by distance)
        const auto same = std::find_if(at.begin(), at.end(), [&](std::size_t k) {
            if (!s.world) return true;
            const auto& o = s.found.lines[s.groups[k].at[0]];
            return std::hypot((o.lat - l.lat) * 111.2, (o.lon - l.lon) * 111.2 * std::cos(l.lat * 0.0174533)) < 15.0;
        });
        std::size_t k;
        if (same == at.end()) {
            Group n;
            n.key = base + "|" + std::to_string(l.osm_id) + "|" + std::to_string(at.size());
            n.number = std::atoi(l.ref.c_str());
            n.title = l.ref + "  " + who;
            n.place = l.place;
            k = s.groups.size();
            at.push_back(k);
            s.groups.push_back(std::move(n));
            ++s.countries[l.cc];
        } else k = *same;
        auto& g = s.groups[k];
        g.rank = all || s.world ? 0 : (std::min)(g.rank, rg::line_rank(l, s.found_line));
        g.at.push_back(i);
        g.text += lower(l.ref + " " + ends_of(l) + " " + l.name + " " + who + " " + l.network + " " + l.place + "\n");
    }
    if (s.world) { // by country and town; the ones not placed yet at the end
        const auto name = [&](const Group& g) { return rg::country_name(s.found.lines[g.at[0]].cc); };
        std::vector<std::pair<std::string, Group>> v;
        for (auto& g : s.groups) v.emplace_back((s.found.lines[g.at[0]].cc.empty() ? "\xff" : "") + name(g) + "|" + g.place, std::move(g));
        std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        s.groups.clear();
        for (auto& [k, g] : v) s.groups.push_back(std::move(g));
        return;
    }
    std::stable_sort(s.groups.begin(), s.groups.end(), [](const Group& a, const Group& b) { return a.rank < b.rank; });
    if (all) { // 2, 10, 27, then the ones with a name
        std::stable_sort(s.groups.begin(), s.groups.end(), [](const Group& a, const Group& b) {
            const int x = a.number > 0 ? a.number : INT_MAX, y = b.number > 0 ? b.number : INT_MAX;
            return std::tie(x, a.title) < std::tie(y, b.title);
        });
        return;
    }
    if (s.groups.empty() || !pick) return;
    // there and back of the line itself; where several fit as well, the user says which
    const auto& g = s.groups[0];
    if (s.groups.size() > 1 && s.groups[1].rank == g.rank) return;
    if (g.at.size() > 2) s.open_key = g.key;
    for (const std::size_t i : there_and_back(g)) s.choose(s.found.lines[i], true);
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
    else if (p.done) ImGui::TextColored(theme::rgb(theme::success), "%s", rg::last_was_zone() ? tr_lit("Zona lista") : rg::last_was_extension() ? tr_lit("Mapa ampliado") : tr_lit("Mapa terminado"));
    else if (p.cancelled) ImGui::TextUnformatted(rg::last_was_extension() || rg::last_was_zone() ? tr_lit("Cancelado: el mapa quedó como estaba") : tr_lit("Cancelado: queda lo que ya se generó"));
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
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Corta la generación. Lo que ya está hecho queda en el disco."));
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
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("La ciudad donde trabaja la empresa."));
    ImGui::SameLine();
    ImGui::BeginDisabled(busy || s.city[0] == '\0');
    if (ImGui::Button(busy ? tr_lit("Buscando...") : tr_lit("Buscar empresas"), ImVec2(-1.f, 0.f)) || (enter && !busy && s.city[0])) again = true;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr_lit("Lista las empresas que publican sus recorridos en esa ciudad."));
    ImGui::BeginDisabled(busy);
    again |= city_combo();
    ImGui::EndDisabled();
    if (again && !busy) {
        s.feeds = {};
        s.feeds_done = false;
        s.feeds_job = std::async(std::launch::async, [city = std::string(s.city), cc = s.cc, known = s.cities, at = s.city_at, dir = gtfs_cache()] {
            ImportState::Feeds f;
            f.cities = look_up(known, city, cc, f.error);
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
            const bool use = ImGui::Button(tr_lit("Usar"));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Baja el archivo de esta empresa (una sola vez) y busca la línea ahí."));
            if (use) {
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

// "Linea 27", or "Linea 27 (2)" where there is one already.
std::string free_folder(std::string line) {
    for (char& c : line)
        if (std::strchr("<>:\"/\\|?*", c)) c = ' ';
    std::string n = "Linea " + line, base = n;
    for (int k = 2; fs::exists(omsi_root_for_merge() / "maps" / omsi::utf8_to_wide(n)) && k < 50; ++k) n = base + " (" + std::to_string(k) + ")";
    return n;
}

// ---- the window, a screen for each step ----

const char* const kSteps[4] = {"1. Buscar", "2. Elegir la línea", "3. Qué generar", "4. Mapa y servicio"}; // (through tr_lit below)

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

// A combo with every country, by name, with a box to type part of it.
bool country_combo(const char* id, std::string& cc) {
    static std::vector<std::pair<std::string, std::string>> s_all; // name, code
    static std::string s_lang;
    static char s_find[48]{};
    if (s_lang != i18n::language_code()) {
        s_lang = i18n::language_code();
        s_all.clear();
        for (const auto& c : rg::country_codes()) s_all.emplace_back(rg::country_name(c), c);
        std::sort(s_all.begin(), s_all.end());
    }
    bool changed = false;
    const std::string now = cc.empty() ? std::string(tr_lit("Todos los países")) : rg::country_name(cc);
    if (ImGui::BeginCombo(id, now.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::IsWindowAppearing()) s_find[0] = '\0';
        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##find", tr_lit("Escribí parte del nombre"), s_find, sizeof(s_find));
        const auto nd = lower(s_find);
        if (nd.empty() && ImGui::Selectable(tr_lit("Todos los países"), cc.empty())) changed = !cc.empty(), cc.clear();
        for (const auto& [name, code] : s_all) {
            if (!nd.empty() && lower(name).find(nd) == std::string::npos && lower(code) != nd) continue;
            if (ImGui::Selectable((name + "##" + code).c_str(), code == cc)) changed = cc != code, cc = code;
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool pasted_link() {
    const auto& s = is();
    return s.source == 3 ? rg::pasted_relation(s.relation) > 0 : s.source == 0 && (rg::pasted_relation(s.city) > 0 || rg::pasted_relation(s.line) > 0);
}

// Everything the search depends on: another one, another search.
std::string asked_for() {
    const auto& s = is();
    std::string o = std::to_string(s.source) + "|" + s.line + "|";
    if (s.source == 0) o += std::string(s.city) + "|" + s.cc;
    else if (s.source == 3) o += s.relation;
    else if (s.source != 4) o += path_utf8(s.gtfs);
    return o;
}

// What a step lacks to go on ("" nothing).
std::string missing(int step) {
    const auto& s = is();
    if (step == 0) {
        const auto is_link = [](const char* t) { return std::strstr(t, "://") || std::strstr(t, "goo.gl") || std::strstr(t, "maps.app"); };
        if (s.source == 0) {
            if (!pasted_link() && (is_link(s.city) || is_link(s.line))) return tr_lit("Acá no van links de Google Maps: escribí el nombre de la ciudad, por ejemplo Viareggio.");
            if (!s.city[0] && !s.line[0]) return tr_lit("Falta escribir una ciudad, un número de línea o los dos.");
        }
        if (s.source == 1 && s.gtfs.empty()) return tr_lit("Falta elegir el archivo GTFS (.zip).");
        if (s.source == 2 && s.gtfs.empty()) return tr_lit("Falta elegir la empresa: buscá su ciudad y tocá Usar.");
        if (s.source == 3 && !pasted_link()) return tr_lit("Falta pegar el link o el número de la relación.");
    }
    if (step == 1 && s.chosen.empty()) return tr_lit("Falta marcar al menos una línea.");
    if (step == 3) {
        for (const auto& c : s.chosen)
            if (c.osm_id) return tr_lit("Esperá: estoy buscando el recorrido oficial (GTFS) de una de las líneas.");
        if (rg::global_job().snapshot().running) return tr_lit("Ya se está generando un mapa: esperá a que termine o detenelo.");
        if (const auto why = map::invalid_map_folder_reason(omsi_root_for_merge(), s.folder); !why.empty()) return tr_lit(why.c_str());
    }
    return {};
}

void start_search() {
    auto& s = is();
    if (s.search.valid()) { // (the one under way ends first)
        if (s.sweep) s.sweep->stop = true;
        s.search_again = true;
        return;
    }
    s.search_again = false;
    s.asked = asked_for();
    s.found = {};
    s.groups.clear();
    s.countries.clear();
    s.only_cc.clear();
    s.searched = false;
    s.far_away = false;
    s.found_line = s.source == 3 ? "" : s.line;
    s.open_key.clear();
    s.filter[0] = '\0';
    const bool pasted = s.pasted = pasted_link();
    s.world = s.source == 0 && !pasted && !s.city[0];
    s.sweep = s.source == 4 || (s.source == 0 && !pasted) ? std::make_shared<rg::Sweep>() : nullptr;
    s.sweep_seen = 0;
    s.search = std::async(std::launch::async, [sweep = s.sweep, cache = gtfs_cache(), src = s.source, city = std::string(s.source == 3 ? s.relation : s.city),
                                               line = std::string(s.source == 3 ? "" : s.line), zip = s.gtfs, of = s.gtfs_city, known = s.cities, at = s.city_at, pasted, cc = s.cc,
                                               world = s.world] {
        Found f;
        if (src == 4) {
            rg::CityHit c; // (the city, the conurbano and La Plata)
            c.name = "Buenos Aires", c.cc = "AR", c.country = rg::country_name("AR");
            c.s = -35.1, c.n = -34.25, c.w = -59.1, c.e = -57.8, c.lat = -34.6, c.lon = -58.44;
            f.placed = true, f.lat = c.lat, f.lon = c.lon;
            rg::search_everywhere(c, line, cache, sweep);
            std::lock_guard<std::mutex> lk(sweep->mu);
            f.lines = sweep->lines;
            if (f.lines.empty()) f.error = sweep->error;
            return f;
        }
        if (src == 1 || src == 2) {
            f.lines = rg::search_gtfs(zip, line, of.name.empty() ? nullptr : &of, f.error);
            return f;
        }
        if (pasted) {
            f.lines = rg::search_lines(city, line, f.error);
            return f;
        }
        if (world) {
            rg::search_world(line, cc, sweep);
        } else {
            f.cities = look_up(known, city, cc, f.error);
            const std::size_t k = f.cities.text == known.text ? static_cast<std::size_t>(at) : 0;
            if (k >= f.cities.hits.size()) return f;
            const auto& c = f.cities.hits[k];
            f.placed = true, f.lat = c.lat, f.lon = c.lon;
            rg::search_everywhere(c, line, cache, sweep);
        }
        std::lock_guard<std::mutex> lk(sweep->mu);
        f.lines = sweep->lines;
        if (f.lines.empty()) f.error = sweep->error;
        return f;
    });
}

// The lines ticked in the world's list, or pasted as a link: OpenStreetMap only says which line of which town it is. Their
// city's official files are looked through, one line after another, and the ways found there go in the map; a line no
// agency publishes does not.
void run_picks() {
    auto& s = is();
    std::erase_if(s.picks, [](const auto& p) { return p->dropped && !p->job.valid(); });
    bool busy = false;
    for (auto& p : s.picks) {
        if (ready(p->job)) {
            p->got = p->job.get();
            p->state = p->got.empty() ? 3 : 2;
            if (p->state == 3 && !p->dropped)
                for (const auto& o : p->osm) s.choose(o, false);
            if (p->state == 2 && !p->dropped) {
                std::vector<rg::LineVariant> still; // (one of its ways may have been taken out)
                for (const auto& o : p->osm)
                    if (s.chosen_at(o) >= 0) still.push_back(o);
                if (still.size() < p->osm.size()) p->got = rg::official_of(p->got, still);
                std::size_t at = s.chosen.size();
                bool any = false;
                for (const auto& o : p->osm)
                    if (const int k = s.chosen_at(o); k >= 0) {
                        at = (std::min)(at, static_cast<std::size_t>(k));
                        s.chosen.erase(s.chosen.begin() + k);
                        any = true;
                    }
                if (any) {
                    std::erase_if(p->got, [&](const rg::LineVariant& v) { return s.chosen_at(v) >= 0; });
                    for (const auto& v : p->got) s.where[ImportState::key_of(v)] = {p->osm[0].lat, p->osm[0].lon};
                    s.chosen.insert(s.chosen.begin() + static_cast<std::ptrdiff_t>((std::min)(at, s.chosen.size())), p->got.begin(), p->got.end());
                }
            }
        }
        const auto& ways = p->state == 2 ? p->got : p->osm;
        if (!p->dropped && p->state != 3 && std::none_of(ways.begin(), ways.end(), [&](const auto& o) { return s.chosen_at(o) >= 0; })) {
            p->dropped = true; // (taken out meanwhile)
            p->sweep->stop = true;
        }
        busy |= p->job.valid();
    }
    if (busy) return;
    for (auto& p : s.picks)
        if (p->state == 0 && !p->dropped) {
            p->state = 1;
            p->job = std::async(std::launch::async, [osm = p->osm, dir = gtfs_cache(), sweep = p->sweep] { return rg::find_official(osm, dir, sweep); });
            break;
        }
}

// Is this way in the map, itself or as its official one?
std::shared_ptr<ImportState::Pick> pick_of(const rg::LineVariant& v) {
    if (v.osm_id)
        for (auto& p : is().picks)
            if (!p->dropped && p->state == 2 && std::any_of(p->osm.begin(), p->osm.end(), [&](const auto& o) { return o.osm_id == v.osm_id; }) &&
                std::any_of(p->got.begin(), p->got.end(), [](const auto& g) { return is().chosen_at(g) >= 0; }))
                return p;
    return nullptr;
}
bool in_map(const rg::LineVariant& v) { return is().chosen_at(v) >= 0 || pick_of(v); }

void tick(const std::vector<rg::LineVariant>& v, bool on) {
    auto& s = is();
    if (!on) {
        for (const auto& l : v) {
            if (const auto p = pick_of(l)) {
                for (const auto& g : p->got) s.choose(g, false);
                p->dropped = true;
            }
            s.choose(l, false);
        }
        return;
    }
    auto p = std::make_shared<ImportState::Pick>();
    for (const auto& l : v) {
        if (in_map(l)) continue;
        s.choose(l, true);
        if (s.chosen_at(l) >= 0 && l.osm_id) p->osm.push_back(l);
    }
    if (!p->osm.empty()) s.picks.push_back(std::move(p));
}

// "Autolinee Toscane  ·  Viareggio, Italia  ·  12.3 km  ·  30 paradas  ·  con horario oficial"
std::string details_of(const rg::LineVariant& l) {
    std::string o;
    const auto add = [&](const std::string& t) {
        if (!t.empty()) o += (o.empty() ? "" : "  ·  ") + t;
    };
    add(l.place);
    add(l.op.empty() ? l.network : l.op);
    char b[64];
    if (l.km > 0) std::snprintf(b, sizeof(b), "%.1f km", l.km), add(b);
    if (l.stops > 0) std::snprintf(b, sizeof(b), tr_lit("%d paradas"), l.stops), add(b);
    add(l.gtfs_zip.empty() && l.osm_id ? tr_lit("al marcarla se busca su recorrido oficial (GTFS)") : tr_lit("datos oficiales (GTFS)"));
    return o;
}

void step_search(bool& go) {
    auto& s = is();
    if (s.source == 0) say_dim(tr_lit("Escribí tu ciudad, el número de la línea, o los dos: con uno solo alcanza."));
    bool enter = false;
    const float x = (std::max)({ImGui::CalcTextSize(tr_lit("Ciudad")).x, ImGui::CalcTextSize(tr_lit("Línea")).x, ImGui::CalcTextSize(tr_lit("País")).x}) + 24.f;
    const auto label = [&](const char* t) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(t);
        ImGui::SameLine(x);
        ImGui::SetNextItemWidth(-1.f);
    };
    ImGui::Spacing();
    if (s.source == 0) {
        label(tr_lit("Ciudad"));
        enter |= ImGui::InputTextWithHint("##city", tr_lit("Ciudad (ej. Buenos Aires)"), s.city, sizeof(s.city), ImGuiInputTextFlags_EnterReturnsTrue);
        tip(tr_lit("Sola, muestra todas las líneas de esa ciudad. La primera vez baja los archivos de sus empresas y puede tardar un minuto o dos; después quedan guardados."));
    } else if (s.source == 2) {
        draw_feeds();
    } else if (s.source == 1) {
        label(tr_lit("Archivo"));
        if (ImGui::Button(s.gtfs.empty() ? tr_lit("Elegir archivo...") : path_utf8(s.gtfs.filename()).c_str(), ImVec2(-1.f, 0.f))) {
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
        tip(tr_lit("Un archivo GTFS que ya tengas: el .zip con recorridos, paradas y horarios que publican las empresas."));
    } else if (s.source == 4) {
        say_dim(tr_lit("Todos los colectivos de la Ciudad, el conurbano y La Plata. Con un número, sólo esa línea."));
        if (ImGui::SmallButton(tr_lit("Buscar en otra ciudad"))) s.source = 0;
    } else {
        label(tr_lit("Relación"));
        enter |= ImGui::InputTextWithHint("##relation", "https://www.openstreetmap.org/relation/...", s.relation, sizeof(s.relation), ImGuiInputTextFlags_EnterReturnsTrue);
        tip(tr_lit("El link o el número de una relación de OpenStreetMap: sirve para saber qué línea es. El recorrido, las paradas y el horario salen de los datos oficiales (GTFS)."));
    }
    if (s.source != 3) {
        label(tr_lit("Línea"));
        enter |= ImGui::InputTextWithHint("##line", tr_lit("Línea (ej. 84)"), s.line, sizeof(s.line), ImGuiInputTextFlags_EnterReturnsTrue);
        tip(tr_lit("Sola, muestra todas las líneas del mundo con ese número, con su ciudad y su país. Con la ciudad, sólo las de ahí. Vacía, todas las de la ciudad."));
    }
    if (s.source == 0 || s.source == 2) {
        label(tr_lit("País"));
        country_combo("##country", s.cc);
        tip(tr_lit("Opcional. Busca sólo en ese país: es más rápido, y separa las ciudades que se llaman igual."));
    }
    ImGui::Spacing();
    const auto lacks = missing(0);
    ImGui::BeginDisabled(!lacks.empty());
    go |= ImGui::Button(tr_lit("Buscar"), ImVec2(-1.f, 34.f)) || (enter && lacks.empty());
    ImGui::EndDisabled();
    tip(lacks.empty() ? tr_lit("Busca y pasa a la lista para que elijas. Todavía no se genera nada.") : lacks.c_str());
    if (ImGui::Button(tr_lit("Todas las líneas de Buenos Aires"), ImVec2(-1.f, 0.f))) s.source = 4, s.line[0] = '\0', go = true;
    tip(tr_lit("La lista completa de colectivos de la Ciudad, el conurbano y La Plata, ordenada por número y con su empresa. Escribí el número en el filtro para encontrar la tuya."));
    ImGui::Spacing();
    if (ImGui::CollapsingHeader(tr_lit("Más opciones"))) {
        ImGui::RadioButton(tr_lit("Por ciudad o línea"), &s.source, 0);
        tip(tr_lit("Lo normal: mira en los datos oficiales (GTFS) de las empresas de la ciudad."));
        ImGui::RadioButton(tr_lit("Líneas de Buenos Aires"), &s.source, 4);
        tip(tr_lit("La lista completa de colectivos de la Ciudad, el conurbano y La Plata, ordenada por número y con su empresa."));
        ImGui::RadioButton(tr_lit("Elegir la empresa"), &s.source, 2);
        tip(tr_lit("Los recorridos y paradas oficiales (GTFS) que cada empresa le entrega a Google Maps, de miles de ciudades."));
        ImGui::RadioButton(tr_lit("Archivo GTFS (.zip)"), &s.source, 1);
        tip(tr_lit("Un archivo GTFS que ya tengas: el .zip con recorridos, paradas y horarios que publican las empresas."));
        ImGui::RadioButton(tr_lit("Link de OpenStreetMap"), &s.source, 3);
        tip(tr_lit("El link o el número de una relación de OpenStreetMap: sirve para saber qué línea es. El recorrido, las paradas y el horario salen de los datos oficiales (GTFS)."));
    } else tip(tr_lit("Otras formas de encontrar la línea: por empresa, con un archivo GTFS tuyo o con un link de OpenStreetMap."));
    if (live_map_dir().empty()) return;
    const bool busy = rg::global_job().snapshot().running;
    if (ImGui::CollapsingHeader(tr_lit("Ampliar el mapa abierto"))) draw_extend(busy);
    else tip(tr_lit("Suma tiles con calles y casas reales al borde del mapa que tenés abierto, sin tocar lo que ya tiene."));
    if (ImGui::CollapsingHeader(tr_lit("Cambiar el bus de las líneas del mapa abierto"))) {
        static std::string s_bus = "Vehicles\\MAN_NL_NG\\MAN_EN92_main.bus";
        ImGui::SetNextItemWidth(-120.f);
        bus_combo("##openbus", s_bus);
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Aplicar"), ImVec2(-1.f, 0.f))) request_set_bus(s_bus);
        tip(tr_lit("Pone este bus en los horarios del mapa abierto. El mapa no cambia."));
    } else tip(tr_lit("Pone este bus en los horarios del mapa abierto. El mapa no cambia."));
}

void draw_found(float height) {
    auto& s = is();
    struct Row {
        std::size_t g;
        int way; // -1: the line itself
    };
    static std::vector<Row> s_rows;
    s_rows.clear();
    std::vector<std::string> words;
    {
        std::string w;
        for (const char c : lower(s.filter) + " ")
            if (c != ' ') w += c;
            else if (!w.empty()) words.push_back(std::exchange(w, {}));
    }
    for (std::size_t i = 0; i < s.groups.size(); ++i) {
        const auto& g = s.groups[i];
        if (!s.only_cc.empty() && s.found.lines[g.at[0]].cc != s.only_cc) continue;
        if (!std::all_of(words.begin(), words.end(), [&](const std::string& w) {
                if (s.source == 4 && w.find_first_not_of("0123456789") == std::string::npos) return s.found.lines[g.at[0]].ref.rfind(w, 0) == 0; // (a line's number)
                return g.text.find(w) != std::string::npos;
            })) continue;
        s_rows.push_back({i, -1});
        if (s.open_key == g.key)
            for (int k = 0; k < static_cast<int>(g.at.size()); ++k) s_rows.push_back({i, k});
    }
    ImGui::BeginChild("##dirs", ImVec2(0.f, height), ImGuiChildFlags_Borders);
    if (s_rows.empty() && !s.groups.empty()) say_dim(tr_lit("Nada coincide con el filtro."));
    const float under = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
    const float gap = ImGui::GetStyle().ItemSpacing.y;
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(s_rows.size()), ImGui::GetFrameHeight() + ImGui::GetTextLineHeight() + gap * 2.f);
    while (clip.Step())
        for (int n = clip.DisplayStart; n < clip.DisplayEnd; ++n) {
            const Row row = s_rows[static_cast<std::size_t>(n)];
            const Group& g = s.groups[row.g];
            const auto& l = s.found.lines[g.at[row.way < 0 ? 0 : static_cast<std::size_t>(row.way)]];
            ImGui::PushID(g.key.c_str());
            ImGui::PushID(row.way);
            const float in = row.way < 0 ? 0.f : under;
            if (in > 0) ImGui::Indent(in);
            const std::string ends = ends_of(l), sign = sign_of(l);
            std::string text = row.way < 0 ? l.ref + "   " + ends : sign;
            if (row.way < 0 && sign != l.to && sign != ends) text += "   (" + sign + ")"; // ("Ramal 1: a Pte. Saavedra")
            const bool more = row.way < 0 && g.at.size() > 2;
            const std::string open = !more ? "" : s.open_key == g.key ? tr_lit("Cerrar") : std::string(tr_lit("Ramales")) + " (" + std::to_string(g.at.size()) + ")";
            const float bw = more ? ImGui::CalcTextSize(open.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.f + 8.f : 0.f;
            const float right = ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX();
            bool on = row.way < 0 ? std::any_of(g.at.begin(), g.at.end(), [&](std::size_t i) { return in_map(s.found.lines[i]); }) : in_map(l);
            if (ImGui::Checkbox((fit(text, ImGui::GetContentRegionAvail().x - under - bw - 4.f) + "###on").c_str(), &on)) {
                std::vector<rg::LineVariant> v;
                if (row.way >= 0) v.push_back(l);
                else
                    for (const std::size_t i : on ? there_and_back(g) : g.at) v.push_back(s.found.lines[i]);
                tick(v, on);
            }
            if (ImGui::IsItemHovered())
                tip((text + "\n" + (l.name.empty() || l.name == ends ? "" : l.name + "\n") + details_of(l) + "\n\n" +
                     (row.way < 0 ? tr_lit("Al marcarla entran la ida y la vuelta.") : tr_lit("Marcá la ida y la vuelta de un mismo ramal.")))
                        .c_str());
            if (more) {
                ImGui::SameLine(right - bw + 8.f);
                if (ImGui::SmallButton((open + "###more").c_str())) s.open_key = s.open_key == g.key ? std::string() : g.key;
                tip(tr_lit("Muestra cada recorrido de la línea por separado, para elegir uno."));
            }
            ImGui::Indent(under);
            ImGui::TextDisabled("%s", fit(row.way < 0 || ends == sign ? details_of(l) : ends + "  ·  " + details_of(l), ImGui::GetContentRegionAvail().x).c_str());
            ImGui::Unindent(under);
            if (in > 0) ImGui::Unindent(in);
            ImGui::PopID();
            ImGui::PopID();
        }
    ImGui::EndChild();
}

void draw_picks() {
    auto& s = is();
    for (std::size_t i = 0; i < s.picks.size(); ++i) {
        auto& p = *s.picks[i];
        if (p.dropped) continue;
        const std::string line = std::string(tr_lit("Línea")) + " " + p.osm[0].ref + ": ";
        ImGui::PushID(2000 + static_cast<int>(i));
        if (p.state < 2) {
            int done = 0, total = 0;
            {
                std::lock_guard<std::mutex> lk(p.sweep->mu);
                done = p.sweep->done, total = p.sweep->total;
            }
            if (ImGui::SmallButton(tr_lit("Detener"))) {
                p.sweep->stop = true;
                if (p.state == 0) {
                    p.state = 3;
                    for (const auto& o : p.osm) s.choose(o, false);
                }
            }
            tip(tr_lit("Deja de buscar los datos oficiales: la línea no entra en el mapa."));
            ImGui::SameLine();
            char b[48]{};
            if (total > 0) std::snprintf(b, sizeof(b), " (%d / %d)", done, total);
            say_dim((line + tr_lit("buscando su recorrido y horario oficiales...") + b).c_str());
        } else if (p.state == 2) {
            say((line + tr_lit("va con el recorrido y el horario oficiales.")).c_str(), theme::rgb(theme::success));
        } else {
            say_dim((line + tr_lit("su empresa no publica el recorrido (GTFS), así que no entra en el mapa. Si tenés su archivo .zip, usalo en Buscar, Más opciones.")).c_str());
        }
        ImGui::PopID();
    }
}

void step_line() {
    auto& s = is();
    const bool busy = s.search.valid();
    if (s.sweep) {
        std::string now;
        int done = 0, total = 0;
        {
            std::lock_guard<std::mutex> lk(s.sweep->mu);
            now = s.sweep->now, done = s.sweep->done, total = s.sweep->total;
        }
        if (ImGui::SmallButton((std::string(tr_lit("Detener")) + "##sweep").c_str())) s.sweep->stop = true;
        tip(tr_lit("Corta la búsqueda y deja las líneas que ya aparecieron."));
        ImGui::SameLine();
        char b[96];
        std::snprintf(b, sizeof(b), tr_lit("Fuentes revisadas: %d de %d"), done, total);
        ImGui::TextDisabled("%s", fit(std::string(b) + (now.empty() ? "" : " · " + now), ImGui::GetContentRegionAvail().x).c_str());
    } else if (busy) {
        ImGui::TextDisabled("%s", tr_lit("Buscando..."));
    }
    if (s.source == 0) {
        ImGui::BeginDisabled(busy);
        const bool other = city_combo();
        ImGui::EndDisabled();
        if (other) start_search();
    }
    if (s.searched && s.found.lines.empty()) {
        say(s.found.error.empty() ? tr_lit("No encontré esa línea") : s.found.error.c_str(), theme::rgb(theme::warning));
        say_dim(tr_lit("Volvé atrás y probá con la ciudad sola, o con otro nombre."));
    }
    static float s_below = 60.f; // (what goes under the list, as tall as it was in the last frame)
    if (!s.found.lines.empty()) {
        ImGui::PushTextWrapPos(0.f);
        ImGui::Text(tr_lit("Encontré %d líneas. Marcá la tuya:"), static_cast<int>(s.groups.size()));
        ImGui::PopTextWrapPos();
        const bool lands = s.countries.size() > 1 || (s.world && !s.countries.empty());
        if (lands) {
            ImGui::SetNextItemWidth(260.f);
            const auto label = [&](const std::string& cc, int n) { return (cc.empty() ? std::string(tr_lit("País por confirmar")) : rg::country_name(cc)) + " (" + std::to_string(n) + ")"; };
            const auto at = s.countries.find(s.only_cc);
            if (at == s.countries.end()) s.only_cc.clear();
            if (ImGui::BeginCombo("##lands", s.only_cc.empty() ? tr_lit("Todos los países") : label(at->first, at->second).c_str(), ImGuiComboFlags_HeightLarge)) {
                if (ImGui::Selectable(tr_lit("Todos los países"), s.only_cc.empty())) s.only_cc.clear();
                std::vector<std::pair<std::string, std::string>> v;
                for (const auto& [cc, n] : s.countries)
                    if (!cc.empty()) v.emplace_back(label(cc, n), cc);
                std::sort(v.begin(), v.end());
                for (const auto& [name, cc] : v)
                    if (ImGui::Selectable((name + "##" + cc).c_str(), cc == s.only_cc)) s.only_cc = cc;
                ImGui::EndCombo();
            }
            tip(tr_lit("Deja en la lista sólo las de un país. El número es cuántas líneas encontré ahí."));
            ImGui::SameLine();
        }
        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##filter", tr_lit("Filtrar: ciudad, empresa, barrio..."), s.filter, sizeof(s.filter));
        tip(tr_lit("Deja en la lista sólo las que tengan esas palabras, en cualquier orden."));
        draw_found((std::max)(170.f, ImGui::GetContentRegionAvail().y - s_below - ImGui::GetStyle().ItemSpacing.y));
    }
    const float y0 = ImGui::GetCursorPosY();
    if (s.far_away) say(tr_lit("Esa línea es de otra ciudad, a más de 150 km de las elegidas: sacá primero las otras."), theme::rgb(theme::warning));
    if (!s.chosen.empty()) {
        ImGui::Text(tr_lit("El mapa lleva %d recorridos:"), static_cast<int>(s.chosen.size()));
        ImGui::SameLine();
        if (ImGui::SmallButton(tr_lit("Sumar otra línea"))) s.go_to = 0, s.line[0] = '\0';
        tip(tr_lit("Vuelve a buscar para agregar otra línea al mismo mapa. Las elegidas quedan, y después se pueden manejar todas."));
        const float row = ImGui::GetTextLineHeightWithSpacing() + 2.f;
        ImGui::BeginChild("##chosen", ImVec2(0.f, row * static_cast<float>((std::min)(s.chosen.size(), std::size_t{4})) + 4.f));
        int gone = -1;
        for (std::size_t i = 0; i < s.chosen.size(); ++i) {
            const auto& l = s.chosen[i];
            ImGui::PushID(1000 + static_cast<int>(i));
            if (ImGui::SmallButton("x")) gone = static_cast<int>(i);
            tip(tr_lit("Saca este recorrido del mapa."));
            ImGui::SameLine();
            const std::string t = l.ref + ": " + sign_of(l) + (l.place.empty() ? "" : "  (" + l.place + ")");
            ImGui::TextUnformatted(fit(t, ImGui::GetContentRegionAvail().x).c_str());
            tip(t.c_str());
            ImGui::PopID();
        }
        if (gone >= 0) s.chosen.erase(s.chosen.begin() + gone);
        ImGui::EndChild();
        draw_picks();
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
    draw_texture_source(o.textures, omsi_root_for_merge());
}

// Somewhere on the lines chosen, for what depends on the place.
bool spot_of_map(double& la, double& lo) {
    const auto& s = is();
    for (const auto& c : s.chosen) {
        if (c.lat != 0 || c.lon != 0) return la = c.lat, lo = c.lon, true;
        if (const auto w = s.where.find(ImportState::key_of(c)); w != s.where.end()) return la = w->second.first, lo = w->second.second, true;
    }
    return false;
}

void step_map() {
    auto& s = is();
    auto& o = s.opt;
    ImGui::SeparatorText(tr_lit("Nombre"));
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##folder", tr_lit("Carpeta del mapa (ej. Linea 59)"), s.folder, sizeof(s.folder));
    tip(tr_lit("Con este nombre aparece en OMSI y en el editor. Es una carpeta nueva dentro de maps: nunca pisa otro mapa."));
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
    for (const auto& p : s.picks)
        if (!p->dropped && p->state < 2) {
            draw_picks();
            break;
        }
    ImGui::Spacing();
    say_dim((std::string(tr_lit("Datos: © OpenStreetMap contributors (ODbL) · alturas:")) + " " + map::elevation_provider_label(o.elevation) + " · " + map::satellite_provider_label(o.satellite)).c_str());
}

// The four steps in a row, the ones that can be gone to in colour.
void draw_steps(const std::function<bool(int)>& open) {
    auto& s = is();
    const char* const what[4] = {tr_lit("Qué línea querés: por ciudad, por número o los dos."), tr_lit("Marcá en la lista la línea del mapa. Pueden ser varias."),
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

void draw_window() {
    auto& s = is();
    if (ready(s.search)) {
        s.found = s.search.get();
        if (!s.found.cities.hits.empty()) {
            if (s.found.cities.text != s.cities.text) s.city_at = 0;
            s.cities = s.found.cities;
        }
        group_found(!s.search_again);
        if (s.pasted && !s.groups.empty())
            {
            std::vector<rg::LineVariant> v;
            for (const std::size_t i : there_and_back(s.groups[0])) v.push_back(s.found.lines[i]);
            tick(v, true);
        }
        s.searched = true;
        s.sweep.reset();
    }
    if (s.search_again && !s.search.valid()) start_search();
    if (s.sweep) { // what has been found so far
        std::lock_guard<std::mutex> lk(s.sweep->mu);
        if (s.sweep->version != s.sweep_seen) {
            s.sweep_seen = s.sweep->version;
            s.found.lines = s.sweep->lines;
            group_found(false);
        }
    }
    run_picks();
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
    const auto open = [&](int i) { return i == 0 || (i == 1 ? missing(0).empty() || !s.found.lines.empty() || !s.chosen.empty() : !s.chosen.empty()); };
    draw_steps(open);
    bool next = false;
    const std::string lacks = missing(s.step);
    const float gap = ImGui::GetStyle().ItemSpacing.y, wide = ImGui::GetContentRegionAvail().x;
    float foot = 34.f + gap * 2.f; // (the buttons stay in sight)
    if (!lacks.empty()) foot += ImGui::CalcTextSize(lacks.c_str(), nullptr, false, wide).y + gap;
    const char* const kBody[4] = {"##body1", "##body2", "##body3", "##body4"}; // (each step keeps its own scroll)
    ImGui::BeginChild(kBody[s.step], ImVec2(0.f, -foot));
    if (s.step == 0) step_search(next);
    else if (s.step == 1) step_line();
    else if (s.step == 2) step_what();
    else step_map();
    ImGui::EndChild();
    ImGui::Spacing();
    if (!lacks.empty()) say(lacks.c_str(), theme::rgb(theme::warning));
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
        const float quick = wide_of(tr_lit("Generar sin ver"));
        if (ImGui::Button(tr_lit("Generar sin ver"), ImVec2(quick, 34.f)) && !s.chosen.empty()) start_job(options());
        tip(lacks.empty() ? tr_lit("Empieza ya, de fondo: podés seguir usando el editor y entrar al mapa mientras se completa.") : lacks.c_str());
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Ver recorrido y generar"), ImVec2(-1.f, 34.f)) && !s.chosen.empty()) open_route_preview(options(), start_job);
        ImGui::EndDisabled();
        tip(lacks.empty() ? tr_lit("Muestra en pantalla completa las calles que se van a generar, para sumar o sacar antes de empezar.") : lacks.c_str());
    }
    ImGui::End();
    if (s.go_to >= 0) {
        if (at == 0 && s.go_to == 1 && missing(0).empty() && (s.asked != asked_for() || (s.found.lines.empty() && !s.search.valid()))) start_search();
        s.step = s.go_to;
    }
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
    if (ImGui::Begin((std::string(rg::last_was_zone() ? tr_lit("Generando la zona") : rg::last_was_extension() ? tr_lit("Ampliando el mapa") : tr_lit("Generando el mapa de la línea")) + "###feditor_route_strip").c_str(), &keep,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing))
        draw_progress(p, true);
    ImGui::End();
    if (!keep) s.strip_closed = true;
}

} // namespace omsi::ui::map_hub
