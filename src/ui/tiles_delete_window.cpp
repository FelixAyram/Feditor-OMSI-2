// «Borrar tiles…»: the open map's tiles in a grid, several to mark, and what goes with them said before it is done.
#include "omsi/map_tiles_delete.hpp"
#include "omsi/map_types.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/route_map_gen.hpp"
#include "ui/i18n.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>
#include <future>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
using i18n::tr_lit;
using Key = std::pair<std::int32_t, std::int32_t>;

namespace {

struct Gone {
    bool open = false;
    fs::path map;
    std::set<Key> have, pick;
    std::set<Key> told_for;              // what `told` is of
    map::TilesGone told;
    std::future<map::TilesGone> look, work;
    std::string error;
};
Gone& gs() {
    static Gone g;
    return g;
}
bool ready(const std::future<map::TilesGone>& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

} // namespace

void open_delete_tiles(std::int32_t gx, std::int32_t gy) {
    auto& g = gs();
    if (g.work.valid()) return;
    g.open = true;
    g.map = live_map_dir();
    g.have.clear(), g.pick.clear(), g.told_for.clear(), g.told = {}, g.error.clear();
    if (const auto m = map::load_global_map(g.map / "global.cfg"))
        for (const auto& t : m->tiles) g.have.insert({t.grid_x, t.grid_y});
    if (g.have.count({gx, gy})) g.pick.insert({gx, gy});
}

void draw_delete_tiles() {
    auto& g = gs();
    if (ready(g.look)) g.told = g.look.get();
    if (ready(g.work)) {
        const auto r = g.work.get();
        g.error = r.error;
        if (r.error.empty()) {
            g.open = false;
            request_reload_map();
        }
    }
    if (g.open && g.map != live_map_dir() && !g.work.valid()) g.open = false; // (another map)
    if (!g.open) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2((std::min)(560.f, vp->Size.x - 20.f), 0.f)); // (as high as what it says, which comes later)
    if (!ImGui::Begin((std::string(tr_lit("Borrar tiles")) + "###feditor_tiles_gone").c_str(), &g.open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    if (g.have.empty()) {
        ImGui::TextWrapped("%s", tr_lit("No se pudo leer el global.cfg del mapa"));
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("%s", tr_lit("Hacé clic en los tiles que querés borrar. Con el botón apretado se marcan varios."));
    int x0 = INT_MAX, x1 = INT_MIN, y0 = INT_MAX, y1 = INT_MIN;
    for (const auto& k : g.have) x0 = (std::min)(x0, k.first), x1 = (std::max)(x1, k.first), y0 = (std::min)(y0, k.second), y1 = (std::max)(y1, k.second);
    const int nx = x1 - x0 + 1, ny = y1 - y0 + 1;
    const float cs = (std::clamp)((std::min)((ImGui::GetContentRegionAvail().x - 16.f) / static_cast<float>(nx), 320.f / static_cast<float>(ny)), 9.f, 30.f);
    const bool busy = g.work.valid();
    ImGui::BeginChild("##grid", ImVec2(0.f, (std::min)(340.f, cs * static_cast<float>(ny) + 18.f)), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##tiles", ImVec2(cs * static_cast<float>(nx), cs * static_cast<float>(ny)));
    Key over{INT_MIN, INT_MIN};
    if (ImGui::IsItemHovered()) {
        const ImVec2 m = ImGui::GetIO().MousePos;
        over = {x0 + static_cast<int>((m.x - at.x) / cs), y1 - static_cast<int>((m.y - at.y) / cs)}; // (north up)
        if (g.have.count(over)) {
            static bool s_mark = true;
            if (!busy && ImGui::IsItemClicked()) s_mark = !g.pick.count(over);
            if (!busy && ImGui::IsItemActive()) {
                if (s_mark) g.pick.insert(over);
                else g.pick.erase(over);
            }
            ImGui::SetTooltip("%d, %d", over.first, over.second);
        }
    }
    auto* dl = ImGui::GetWindowDrawList();
    const ImVec2 c0 = ImGui::GetWindowPos(), c1(c0.x + ImGui::GetWindowSize().x, c0.y + ImGui::GetWindowSize().y);
    for (const auto& k : g.have) {
        const ImVec2 a(at.x + cs * static_cast<float>(k.first - x0) + 1.f, at.y + cs * static_cast<float>(y1 - k.second) + 1.f), b(a.x + cs - 2.f, a.y + cs - 2.f);
        if (b.x < c0.x || b.y < c0.y || a.x > c1.x || a.y > c1.y) continue;
        dl->AddRectFilled(a, b, g.pick.count(k) ? ImGui::GetColorU32(theme::rgb(theme::danger)) : ImGui::GetColorU32(ImGuiCol_TextDisabled), 2.f);
        if (k == over) dl->AddRect(a, b, ImGui::GetColorU32(ImGuiCol_Text), 2.f);
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(busy);
    if (ImGui::SmallButton(tr_lit("Ninguno"))) g.pick.clear();
    ImGui::EndDisabled();

    if (!g.look.valid() && !busy && g.told_for != g.pick && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        g.told_for = g.pick, g.told = {};
        if (!g.pick.empty())
            g.look = std::async(std::launch::async, [dir = g.map, v = std::vector<Key>(g.pick.begin(), g.pick.end())] { return map::look_at_tiles_gone(dir, v); });
    }
    const bool known = !g.look.valid() && g.told_for == g.pick && !g.pick.empty();
    char b[300];
    if (known && g.told.error.empty() && g.told.trips + g.told.stops + g.told.entries > 0) {
        std::snprintf(b, sizeof(b), tr_lit("También salen del mapa %d viajes que pasan por ahí, %d paradas de la lista y %d puntos de entrada."), g.told.trips, g.told.stops, g.told.entries);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", b);
        ImGui::PopStyleColor();
    }
    if (known && !g.told.error.empty()) ImGui::TextColored(theme::rgb(theme::warning), "%s", g.told.error.c_str());
    if (!g.error.empty()) ImGui::TextColored(theme::rgb(theme::danger), "%s", g.error.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
    ImGui::TextWrapped("%s", tr_lit("Antes se guarda un punto de restauración. Después el mapa se vuelve a abrir, y los cambios sin guardar se pierden: guardalo antes."));
    ImGui::PopStyleColor();
    const bool making = omsi::routegen::global_job().snapshot().running; // (it may be writing this map's list)
    if (making) ImGui::TextWrapped("%s", tr_lit("Esperá a que termine el mapa que se está generando."));
    std::snprintf(b, sizeof(b), tr_lit("Borrar %d tiles"), static_cast<int>(g.pick.size()));
    ImGui::BeginDisabled(busy || making || !known || !g.told.error.empty());
    if (ImGui::Button(busy ? tr_lit("Borrando…") : b, ImVec2(-1.f, 30.f))) {
        g.error.clear();
        g.work = std::async(std::launch::async, [dir = g.map, v = std::vector<Key>(g.pick.begin(), g.pick.end())] { return map::delete_map_tiles(dir, v); });
    }
    ImGui::EndDisabled();
    ImGui::End();
}

} // namespace omsi::ui::map_hub
