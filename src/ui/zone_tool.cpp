#include "ui/zone_tool.hpp"

#include "omsi/map_geo_tools.hpp"
#include "routegen/zone.hpp"
#include "ui/i18n.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <memory>

namespace omsi::ui::zone_tool {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using i18n::tr_lit;

namespace {

struct Look { // one search: its own job, so that a new outline can drop it
    std::shared_ptr<rg::Job> job = std::make_shared<rg::Job>();
    std::future<rg::ZoneLook> f;
};
struct State {
    Context c;
    int pick = 0;                    // 0 tiles, 1 rectangle, 2 freehand
    std::vector<rg::LatLon> poly;    // the outline
    std::vector<XY> drag;            // while it is drawn
    XY from{};
    bool dragging = false, was = false;
    std::vector<Look> looks;         // the last one counts, the others are only waited for
    std::optional<rg::ZoneLook> found;
    bool houses = true, trees = true, lamps = true, parked = true, water = true, clear = false;
    bool show[rg::ZoneLook::kinds];
    bool ask_save = false;           // made, but the map's changes could not be saved
    std::string said;
    bool said_bad = false;
    std::optional<rg::LatLon> go;    // after the map is read again
    float go_z = 0;
    // the outline and the finds in the editor's metres (kept: some hundreds of houses)
    std::vector<XY> poly_xy;
    std::vector<std::vector<XY>> lines_xy;
    std::vector<XY> marks[4];
    const map::MapTileLayout* placed_on = nullptr;
    std::int32_t placed_x = 0, placed_y = 0;
    float placed_ox = 0, placed_oy = 0;
    bool placed = false;
    State() { std::fill(std::begin(show), std::end(show), true); }
};
State& st() {
    static State s;
    return s;
}

const ImU32 kCol[rg::ZoneLook::kinds] = {IM_COL32(255, 210, 70, 255), IM_COL32(255, 130, 40, 255), IM_COL32(190, 190, 200, 200), IM_COL32(225, 120, 120, 230),
                                         IM_COL32(70, 160, 255, 255), IM_COL32(90, 210, 100, 230), IM_COL32(200, 110, 255, 255), IM_COL32(170, 125, 80, 255)};

// Between the editor's metres and the Earth, by the tile's corners (over 611 m the error is under a centimetre).
map::GridTileRect rect_of(const Context& c, std::int32_t gx, std::int32_t gy) {
    auto r = map::grid_tile_rect_at(*c.global, *c.layout, gx, gy);
    r.origin_x -= c.ox, r.origin_y -= c.oy;
    return r;
}
map::ActiveTileAtWorld cell_at(const Context& c, XY p) { return map::grid_cell_at_world_xy(*c.global, *c.layout, p.first + c.ox, p.second + c.oy); }
std::optional<rg::LatLon> to_earth(const Context& c, XY p) {
    if (!c.global || !c.layout) return {};
    const auto t = cell_at(c, p);
    const auto r = rect_of(c, t.grid_x, t.grid_y);
    const auto b = map::tile_wgs84_bounds(*c.global, *c.layout, t.grid_x, t.grid_y, c.ref_lat, c.ref_lon);
    if (!b || r.width_m < 1.f || r.height_m < 1.f) return {};
    return rg::LatLon{b->south + (b->north - b->south) * (p.second - r.origin_y) / r.height_m, b->west + (b->east - b->west) * (p.first - r.origin_x) / r.width_m};
}
XY to_map(const Context& c, rg::LatLon q, std::int32_t& gx, std::int32_t& gy) { // gx, gy: a tile near there, then the very one
    for (int n = 0; n < 6; ++n) {
        const auto b = map::tile_wgs84_bounds(*c.global, *c.layout, gx, gy, c.ref_lat, c.ref_lon);
        if (!b) return {};
        const double fx = (q.second - b->west) / (b->east - b->west), fy = (q.first - b->south) / (b->north - b->south);
        const auto dx = static_cast<std::int32_t>(std::floor(fx)), dy = static_cast<std::int32_t>(std::floor(fy));
        if ((dx || dy) && n < 5) {
            gx += dx, gy += dy;
            continue;
        }
        const auto r = rect_of(c, gx, gy);
        return {r.origin_x + static_cast<float>(fx * r.width_m), r.origin_y + static_cast<float>(fy * r.height_m)};
    }
    return {};
}

rg::ZoneRequest request() {
    const auto& s = st();
    rg::ZoneRequest q;
    q.omsi_root = s.c.omsi_root;
    q.map_dir = s.c.live_map_dir;
    q.poly = s.poly;
    q.ref_lat = s.c.ref_lat, q.ref_lon = s.c.ref_lon;
    q.clear = s.clear;
    q.water = s.water;
    q.opt.buildings = s.houses;
    q.opt.trees = s.trees;
    q.opt.lamps = s.lamps;
    q.opt.parked = s.parked;
    return q;
}

void drop_looks() {
    for (auto& l : st().looks) l.job->cancel();
}
void look() {
    auto& s = st();
    drop_looks();
    s.found.reset();
    s.placed = false;
    if (s.poly.size() < 3 || s.c.live_map_dir.empty()) return;
    Look l;
    l.f = std::async(std::launch::async, [q = request(), j = l.job] { return rg::look_at_zone(q, *j); });
    s.looks.push_back(std::move(l));
}
void poll() {
    auto& s = st();
    for (std::size_t i = 0; i < s.looks.size();) {
        auto& l = s.looks[i];
        if (l.f.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++i;
            continue;
        }
        const bool last = i + 1 == s.looks.size() && !l.job->cancelled();
        rg::ZoneLook r;
        try {
            r = l.f.get();
        } catch (const std::exception& e) {
            r.error = e.what();
        }
        if (last) s.found = std::move(r), s.placed = false;
        s.looks.erase(s.looks.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void set_outline(const std::vector<XY>& w) {
    auto& s = st();
    std::vector<rg::LatLon> p;
    for (const auto& q : w)
        if (const auto e = to_earth(s.c, q)) p.push_back(*e);
    if (p.size() < 3) return;
    s.poly = std::move(p);
    s.said.clear();
    look();
}

// the tiles from a to b, as a rectangle
std::vector<XY> tiles_between(XY a, XY b) {
    const auto& c = st().c;
    const auto s = cell_at(c, a), t = cell_at(c, b);
    const auto lo = rect_of(c, (std::min)(s.grid_x, t.grid_x), (std::min)(s.grid_y, t.grid_y));
    const auto hi = rect_of(c, (std::max)(s.grid_x, t.grid_x), (std::max)(s.grid_y, t.grid_y));
    // (a hair inside: the tiles beside it are none of its business)
    const float x0 = lo.origin_x + 0.5f, y0 = lo.origin_y + 0.5f, x1 = hi.origin_x + hi.width_m - 0.5f, y1 = hi.origin_y + hi.height_m - 0.5f;
    return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}
std::vector<XY> outline_of_drag() {
    const auto& s = st();
    if (s.drag.empty()) return {};
    const XY a = s.from, b = s.drag.back();
    if (s.pick == 0) return tiles_between(a, b);
    if (s.pick == 1) return {{(std::min)(a.first, b.first), (std::min)(a.second, b.second)}, {(std::max)(a.first, b.first), (std::min)(a.second, b.second)},
                             {(std::max)(a.first, b.first), (std::max)(a.second, b.second)}, {(std::min)(a.first, b.first), (std::max)(a.second, b.second)}};
    return s.drag;
}

void place() { // the finds, where the editor has them
    auto& s = st();
    const auto& c = s.c;
    if (!c.global || !c.layout || c.global->tiles.empty()) return;
    const bool same = s.placed && s.placed_on == c.layout && s.placed_x == c.layout->origin_anchor_gx && s.placed_y == c.layout->origin_anchor_gy && s.placed_ox == c.ox && s.placed_oy == c.oy;
    if (same) return;
    s.placed_ox = c.ox, s.placed_oy = c.oy;
    s.placed = true, s.placed_on = c.layout, s.placed_x = c.layout->origin_anchor_gx, s.placed_y = c.layout->origin_anchor_gy;
    std::int32_t gx = c.global->tiles.front().grid_x, gy = c.global->tiles.front().grid_y;
    const auto at = [&](rg::LatLon q) { return to_map(c, q, gx, gy); };
    s.poly_xy.clear();
    for (const auto& q : s.poly) s.poly_xy.push_back(at(q));
    s.lines_xy.clear();
    for (auto& m : s.marks) m.clear();
    if (!s.found) return;
    for (const auto& l : s.found->lines) {
        std::vector<XY> v;
        for (std::size_t i = 0; i < l.pts.size(); ++i) {
            const XY p = at(l.pts[i]);
            if (!v.empty() && l.kind != rg::ZoneLook::building) { // (long stretches follow the ground)
                const XY a = v.back();
                const int n = (std::min)(60, static_cast<int>(std::hypot(p.first - a.first, p.second - a.second) / 20.f));
                for (int k = 1; k <= n; ++k) {
                    const float f = static_cast<float>(k) / static_cast<float>(n + 1);
                    v.push_back({a.first + (p.first - a.first) * f, a.second + (p.second - a.second) * f});
                }
            }
            v.push_back(p);
        }
        s.lines_xy.push_back(std::move(v));
    }
    const std::vector<rg::LatLon>* from[4] = {&s.found->trees, &s.found->crossings, &s.found->signals, &s.found->stops};
    for (int i = 0; i < 4; ++i)
        for (const auto& q : *from[i]) s.marks[i].push_back(at(q));
}

void tip(const char* t) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.f);
        ImGui::TextUnformatted(t);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void draw_found(const rg::ZoneLook& z) {
    auto& s = st();
    ImGui::Text(tr_lit("%.1f hectáreas · %d tiles reales"), z.area_m2 / 10000.0, z.tiles);
    if (z.photos == z.tiles) ImGui::TextDisabled("%s", tr_lit("Las fotos aéreas ya están: no se baja ninguna"));
    else ImGui::TextDisabled(tr_lit("Fotos aéreas: %d de %d ya están, el resto se baja"), z.photos, z.tiles);
    static const char* const kNames[rg::ZoneLook::kinds] = {"Calles", "Avenidas y rutas", "Sendas y pasajes", "Edificios", "Agua", "Verde y plazas", "Vías de tren / tranvía", "Muelles"}; // (through tr_lit below)
    if (ImGui::BeginTable("##zone_found", 2, ImGuiTableFlags_SizingStretchSame)) {
        for (int i = 0; i < rg::ZoneLook::kinds; ++i) {
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            ImGui::PushStyleColor(ImGuiCol_CheckMark, kCol[i]);
            char b[96];
            std::snprintf(b, sizeof(b), "%s: %d", tr_lit(kNames[i]), z.count[i]);
            ImGui::BeginDisabled(z.count[i] == 0);
            ImGui::Checkbox(b, &s.show[i]);
            ImGui::EndDisabled();
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled(tr_lit("%.1f km de calles · %.1f km de vías"), z.street_km, z.rail_km);
    ImGui::TextDisabled(tr_lit("Mapeados: %d árboles · %d cruces peatonales · %d semáforos · %d paradas"), static_cast<int>(z.trees.size()), static_cast<int>(z.crossings.size()),
                        static_cast<int>(z.signals.size()), static_cast<int>(z.stops.size()));
    if (!z.names.empty() && ImGui::TreeNode("##zone_names", tr_lit("Calles con nombre (%d)"), static_cast<int>(z.names.size()))) {
        for (const auto& n : z.names) ImGui::BulletText("%s", n.c_str());
        ImGui::TreePop();
    }
}

} // namespace

std::optional<std::pair<double, double>> earth_of(XY p) { return to_earth(st().c, p); }
std::optional<XY> map_of(double lat, double lon, XY near_) {
    const auto& c = st().c;
    if (!c.global || !c.layout || !to_earth(c, near_)) return {};
    const auto t = cell_at(c, near_);
    auto gx = t.grid_x, gy = t.grid_y;
    return to_map(c, {lat, lon}, gx, gy);
}

void set_context(const Context& c) {
    auto& s = st();
    if (s.c.live_map_dir != c.live_map_dir && !s.c.live_map_dir.empty() && !c.live_map_dir.empty()) { // another map
        drop_looks();
        s.poly.clear(), s.found.reset(), s.said.clear(), s.go.reset();
        s.placed = s.ask_save = false;
    }
    if (s.c.ref_lat != c.ref_lat || s.c.ref_lon != c.ref_lon) s.placed = false;
    s.c = c;
    poll();
}

void draw_tab(const bool unsaved) {
    auto& s = st();
    auto& job = rg::global_job();
    const bool busy = job.running();
    const auto& c = s.c;
    ImGui::TextWrapped("%s", tr_lit("Marcá una zona del mapa: se muestra qué hay ahí en la realidad y se puede generar con sus calles, casas, árboles, plazas, agua, muelles y vías."));
    if (c.live_map_dir.empty() || !c.global) {
        ImGui::TextDisabled("%s", tr_lit("No hay un mapa abierto"));
        return;
    }
    if (!c.global->world_coordinates && c.ref_lat == 0 && c.ref_lon == 0) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", tr_lit("El mapa no tiene ubicación guardada: no se sabe a qué lugar real corresponde."));
        ImGui::PopStyleColor();
        if (ImGui::Button(tr_lit("Poner la ubicación del mapa"), ImVec2(-1.f, 30.f))) map_hub::open_geo_ref(map_hub::kGeoThenNone);
        return;
    }
    ImGui::BeginDisabled(busy);
    ImGui::RadioButton(tr_lit("Tile"), &s.pick, 0);
    tip(tr_lit("Clic en un tile, o arrastrá para tomar varios."));
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("Rectángulo"), &s.pick, 1);
    tip(tr_lit("Arrastrá sobre el terreno de una esquina a la otra."));
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("Lazo##zone"), &s.pick, 2);
    tip(tr_lit("Dibujá el contorno a mano alzada; al soltar se cierra."));
    ImGui::EndDisabled();

    if (s.poly.size() < 3) {
        ImGui::TextDisabled("%s", s.pick == 0 ? tr_lit("Hacé clic en un tile del mapa.") : tr_lit("Dibujá la zona sobre el mapa con el botón izquierdo."));
    } else {
        ImGui::SeparatorText(tr_lit("Qué hay ahí"));
        if (!s.looks.empty()) {
            ImGui::TextUnformatted(tr_lit("Buscando en OpenStreetMap... (puede tardar un minuto)"));
        } else if (s.found && !s.found->error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::danger));
            ImGui::TextWrapped("%s", s.found->error.c_str());
            ImGui::PopStyleColor();
            if (ImGui::Button(tr_lit("Buscar de nuevo"))) look();
        } else if (s.found) {
            draw_found(*s.found);
        }
        if (ImGui::SmallButton(tr_lit("Quitar la selección")) && !busy) {
            drop_looks();
            s.poly.clear();
            s.found.reset();
            s.placed = false;
        }
        ImGui::SeparatorText(tr_lit("Qué generar"));
        ImGui::BeginDisabled(busy);
        if (ImGui::BeginTable("##zone_what", 2, ImGuiTableFlags_SizingStretchSame)) {
            const auto box = [](const char* t, bool* v) {
                ImGui::TableNextColumn();
                ImGui::Checkbox(t, v);
            };
            box(tr_lit("Casas y edificios"), &s.houses);
            box(tr_lit("Árboles y plazas"), &s.trees);
            box(tr_lit("Faroles"), &s.lamps);
            box(tr_lit("Autos estacionados"), &s.parked);
            box(tr_lit("Agua"), &s.water);
            ImGui::EndTable();
        }
        ImGui::Checkbox(tr_lit("Sacar antes lo que el mapa ya tiene en la zona"), &s.clear);
        tip(tr_lit("Borra las splines y objetos que están dentro del contorno (no los puntos de entrada). Sin esto, lo nuevo se suma a lo que hay. Si un recorrido pasa por ahí, hay que volver a trazarlo."));
        const bool streets = s.found && s.found->error.empty() && s.found->count[rg::ZoneLook::street] + s.found->count[rg::ZoneLook::main_street] > 0;
        ImGui::BeginDisabled(!streets || c.view_only || !s.looks.empty());
        if (ImGui::Button(tr_lit("Generar esta zona"), ImVec2(-1.f, 32.f))) ImGui::OpenPopup("##zone_go");
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (s.found && s.found->error.empty() && !streets) ImGui::TextDisabled("%s", tr_lit("Ahí no hay ninguna calle: hace falta al menos una."));
        if (ImGui::BeginPopupModal("##zone_go", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(tr_lit("¿Generar la zona en este mapa?"));
            ImGui::TextDisabled("%s", tr_lit("Se prepara aparte mientras seguís editando. Cuando está lista, el mapa se guarda, se hace un\npunto de restauración, la zona entra en sus tiles y el mapa se vuelve a abrir."));
            if (s.clear) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Lo que el mapa tiene dentro del contorno se borra."));
            if (ImGui::Button(tr_lit("Sí, generar"))) {
                s.said = rg::start_zone(job, request());
                s.said_bad = !s.said.empty();
                s.ask_save = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(tr_lit("Cancelar"))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    if (rg::last_was_zone()) {
        const auto p = job.snapshot();
        if (p.running) {
            ImGui::ProgressBar(p.tiles_total > 0 ? static_cast<float>(p.tiles_done) / static_cast<float>(p.tiles_total) : 0.f, ImVec2(-1.f, 0.f));
            ImGui::TextWrapped("%s", p.stage.c_str());
            if (ImGui::Button(tr_lit("Cancelar"))) job.cancel();
        } else if (p.failed) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::danger));
            ImGui::TextWrapped("%s", p.error.c_str());
            ImGui::PopStyleColor();
        }
    }
    if (s.ask_save && waiting(c.live_map_dir) == false && !rg::zone_waiting().empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", tr_lit("La zona está lista, pero el mapa no se pudo guardar antes de sumarla."));
        ImGui::PopStyleColor();
        if (ImGui::Button(tr_lit("Probar de nuevo"))) s.ask_save = false;
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Descartar la zona"))) rg::drop_zone(), s.ask_save = false;
    }
    if (!s.said.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(s.said_bad ? theme::danger : theme::success));
        ImGui::TextWrapped("%s", s.said.c_str());
        ImGui::PopStyleColor();
    }
    if (unsaved) ImGui::TextDisabled("%s", tr_lit("Hay cambios sin guardar: se guardan solos antes de sumar la zona."));
}

void mouse(const std::optional<XY>& at, const bool down, const bool over_ui) {
    auto& s = st();
    const bool pressed = down && !s.was;
    s.was = down;
    if (s.c.view_only || !s.c.global || !s.c.layout || rg::global_job().running() || (!s.c.global->world_coordinates && s.c.ref_lat == 0 && s.c.ref_lon == 0)) {
        s.dragging = false;
        s.drag.clear();
        return;
    }
    if (pressed && !over_ui && at) {
        s.dragging = true;
        s.from = *at;
        s.drag = {*at};
    } else if (down && s.dragging && at) {
        if (s.pick != 2) s.drag = {*at};
        else if (std::hypot(at->first - s.drag.back().first, at->second - s.drag.back().second) > 3.f && s.drag.size() < 600) s.drag.push_back(*at);
    } else if (!down && s.dragging) {
        s.dragging = false;
        const auto w = outline_of_drag();
        s.drag.clear();
        double area = 0;
        for (std::size_t i = 0, j = w.size() - 1; i < w.size(); j = i++) area += static_cast<double>(w[j].first) * w[i].second - static_cast<double>(w[i].first) * w[j].second;
        if (w.size() >= 3 && std::fabs(area) * 0.5 > 400) set_outline(w); // (less than 20 x 20 m: a click)
    }
}

void paint(const float cam_x, const float cam_y, const std::function<void(const std::vector<XY>&, bool, std::uint32_t, std::uint32_t)>& line,
           const std::function<void(float, float, float, std::uint32_t)>& dot) {
    auto& s = st();
    if (!s.c.global || !s.c.layout) return;
    const auto edges = [](const std::vector<XY>& w) { // (long sides follow the ground)
        std::vector<XY> v;
        for (std::size_t i = 0; i < w.size(); ++i) {
            const XY a = w[i], b = w[(i + 1) % w.size()];
            const int n = (std::clamp)(static_cast<int>(std::hypot(b.first - a.first, b.second - a.second) / 15.f), 1, 60);
            for (int k = 0; k < n; ++k) {
                const float f = static_cast<float>(k) / static_cast<float>(n);
                v.push_back({a.first + (b.first - a.first) * f, a.second + (b.second - a.second) * f});
            }
        }
        return v;
    };
    if (s.dragging) {
        if (const auto w = outline_of_drag(); w.size() >= 2) line(edges(w), true, IM_COL32(120, 220, 255, 240), IM_COL32(120, 220, 255, 28));
        return;
    }
    if (s.poly.size() < 3) return;
    place();
    line(edges(s.poly_xy), true, IM_COL32(120, 220, 255, 240), 0);
    if (!s.found) return;
    constexpr float kFar = 1200.f, kHouses = 600.f;
    const auto near_by = [&](XY p, float most) { return std::hypot(p.first - cam_x, p.second - cam_y) < most; };
    for (int pass = 0; pass < 2; ++pass) // (the streets over the rest)
        for (std::size_t i = 0; i < s.lines_xy.size() && i < s.found->lines.size(); ++i) {
            const auto& l = s.found->lines[i];
            const bool street = l.kind == rg::ZoneLook::street || l.kind == rg::ZoneLook::main_street;
            if (street != (pass == 1) || !s.show[l.kind] || s.lines_xy[i].empty()) continue;
            const float most = l.kind == rg::ZoneLook::building ? kHouses : kFar;
            const auto& v = s.lines_xy[i];
            if (!near_by(v.front(), most) && !near_by(v[v.size() / 2], most) && !near_by(v.back(), most)) continue;
            line(v, l.closed, kCol[l.kind], 0);
        }
    static const ImU32 kMark[4] = {IM_COL32(60, 190, 70, 255), IM_COL32(255, 255, 255, 255), IM_COL32(255, 60, 60, 255), IM_COL32(80, 160, 255, 255)};
    for (int m = 0; m < 4; ++m)
        for (const auto& p : s.marks[m])
            if (near_by(p, kHouses)) dot(p.first, p.second, m == 0 ? 3.5f : 4.5f, kMark[m]);
}

bool waiting(const fs::path& live_map_dir) {
    if (st().ask_save || live_map_dir.empty() || rg::global_job().running()) return false;
    const auto w = rg::zone_waiting();
    std::error_code ec;
    return !w.empty() && fs::equivalent(w, live_map_dir, ec);
}
bool put() {
    auto& s = st();
    const auto d = rg::put_zone();
    s.said_bad = !d.error.empty();
    if (s.said_bad) {
        s.said = d.error;
        return false;
    }
    char b[200];
    std::snprintf(b, sizeof(b), tr_lit("Zona generada: %d splines y %d objetos en %d tiles"), d.splines, d.objects, d.tiles);
    s.said = b;
    if (d.removed) {
        std::snprintf(b, sizeof(b), tr_lit(" (se sacaron %d elementos)"), d.removed);
        s.said += b;
    }
    s.said += tr_lit(". Si no te gusta: Mapas → Puntos de restauración.");
    for (const auto& n : d.notes) s.said += "\n- " + n;
    if (!s.poly.empty()) {
        double la = 0, lo = 0;
        for (const auto& q : s.poly) la += q.first, lo += q.second;
        s.go_z = d.z;
        s.go = rg::LatLon{la / static_cast<double>(s.poly.size()), lo / static_cast<double>(s.poly.size())};
    }
    return true;
}
void could_not_save() { st().ask_save = true; }

std::optional<Spot> take_go() {
    auto& s = st();
    if (!s.go || !s.c.global || !s.c.layout || s.c.global->tiles.empty()) return {};
    std::int32_t gx = s.c.global->tiles.front().grid_x, gy = s.c.global->tiles.front().grid_y;
    const auto p = to_map(s.c, *s.go, gx, gy);
    s.go.reset();
    return Spot{p.first, p.second, s.go_z};
}

} // namespace omsi::ui::zone_tool
