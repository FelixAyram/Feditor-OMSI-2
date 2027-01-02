// "Mapas" menu -> "Liberar espacio en el disco…": what Feditor left there that nothing uses any more, or that can be had
// again, with what it takes up. Nothing is deleted but by a click on it.
#include "omsi/map_elsewhere.hpp"
#include "omsi/map_update.hpp"
#include "ui/i18n.hpp"
#include "ui/map_editor_imgui_panel.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <future>
#include <string>
#include <vector>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using i18n::tr_lit;

namespace {

struct Disk {
    bool open = false;
    std::vector<rg::Leftover> list;
    std::future<std::vector<rg::Leftover>> look;
    std::future<std::uintmax_t> del;
    std::vector<fs::path> away; // maps whose disk is not there
    std::future<std::vector<fs::path>> away_look;
    std::atomic<float> at{0.f};
    std::atomic<bool> stop{false};
    std::uintmax_t freed = 0;
    int ask = -1;
    ~Disk() { stop = true; }
};
Disk& ds() {
    static Disk d;
    return d;
}
void look_again() {
    auto& d = ds();
    if (d.look.valid() || d.del.valid()) return;
    d.at = 0.f;
    d.list.clear();
    d.away.clear();
    if (!d.away_look.valid()) d.away_look = std::async(std::launch::async, omsi::map::elsewhere::missing, omsi_root_for_merge());
    d.look = std::async(std::launch::async, [&d, root = omsi_root_for_merge()] { return rg::find_leftovers(root, d.at, d.stop); });
}
std::string size_of(std::uintmax_t b) {
    char t[32];
    const double mb = static_cast<double>(b) / 1048576.0;
    if (mb >= 1024) std::snprintf(t, sizeof(t), "%.1f GB", mb / 1024);
    else std::snprintf(t, sizeof(t), "%.1f MB", mb);
    return t;
}
const char* title_of(rg::Leftover::Kind k) {
    switch (k) {
        case rg::Leftover::previous: return tr_lit("Versión anterior de mapas actualizados");
        case rg::Leftover::library: return tr_lit("Calles y casas de mapas que ya no están");
        case rg::Leftover::unfinished: return tr_lit("Trabajos que quedaron a medias");
        case rg::Leftover::restore: return tr_lit("Puntos de restauración de mapas borrados");
        case rg::Leftover::old_copy: return tr_lit("Copias de edición de versiones viejas de Feditor");
        default: return tr_lit("Descargas guardadas (se vuelven a bajar si hacen falta)");
    }
}
std::string name_of(const rg::Leftover& l) {
    if (l.kind != rg::Leftover::download) return l.name;
    return l.name == "aerial" ? tr_lit("Fotos aéreas") : l.name == "dem" ? tr_lit("Alturas del terreno") : l.name == "regiones" ? tr_lit("Calles de regiones enteras (respaldo)") : tr_lit("Horarios oficiales (GTFS)");
}

} // namespace

void open_disk_window() {
    ds().open = true;
    ds().freed = 0;
    look_again();
}

void draw_disk_window() {
    auto& d = ds();
    const auto ready = [](const auto& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    if (ready(d.look)) d.list = d.look.get();
    if (ready(d.away_look)) d.away = d.away_look.get();
    if (ready(d.del)) {
        d.freed += d.del.get();
        look_again();
    }
    if (!d.open) return;
    ImGui::SetNextWindowSize(ImVec2(620.f, 480.f), ImGuiCond_Appearing);
    if (!ImGui::Begin((std::string(tr_lit("Liberar espacio en el disco")) + "###feditor_disk").c_str(), &d.open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("%s", tr_lit("Lo que dejó Feditor y ya no usa ningún mapa, o se puede volver a bajar. Tus mapas y los mods no se tocan. Nada se borra sin tu clic."));
    if (d.freed) ImGui::TextColored(theme::rgb(theme::success), "%s %s", tr_lit("Espacio liberado:"), size_of(d.freed).c_str());
    ImGui::Separator();
    if (!d.away.empty()) {
        std::string t = tr_lit("No se ofrece borrar calles ni casas: hay mapas en un disco que no está conectado, y no se sabe qué usan.");
        for (const auto& m : d.away) {
            const auto u = m.filename().u8string();
            t += "\n" + std::string(u.begin(), u.end());
        }
        ImGui::TextColored(theme::rgb(theme::warning), "%s", "!");
        ImGui::SameLine();
        ImGui::TextWrapped("%s", t.c_str());
    }
    const bool making = rg::global_job().running();
    if (d.look.valid()) ImGui::ProgressBar(d.at, ImVec2(-1.f, 0.f), tr_lit("Revisando qué usa cada mapa…"));
    else if (d.del.valid()) ImGui::TextUnformatted(tr_lit("Borrando…"));
    else if (d.list.empty()) ImGui::TextDisabled("%s", tr_lit("No hay nada de más."));
    if (making) ImGui::TextDisabled("%s", tr_lit("Se está generando un mapa: esperá a que termine para borrar."));
    ImGui::BeginDisabled(making || d.look.valid() || d.del.valid());
    int go = -1;
    ImGui::BeginChild("##list");
    for (int k = 0; k < rg::Leftover::kinds; ++k) {
        bool head = false;
        for (std::size_t i = 0; i < d.list.size(); ++i) {
            const auto& l = d.list[i];
            if (l.kind != k) continue;
            if (!head) ImGui::SeparatorText(title_of(l.kind)), head = true;
            ImGui::PushID(static_cast<int>(i));
            if (d.ask == static_cast<int>(i)) {
                if (ImGui::SmallButton(tr_lit("Sí, borrar"))) go = static_cast<int>(i);
                ImGui::SameLine();
                if (ImGui::SmallButton(tr_lit("Cancelar"))) d.ask = -1;
            } else if (ImGui::SmallButton(tr_lit("Borrar"))) {
                d.ask = static_cast<int>(i);
            }
            ImGui::SameLine(170.f);
            ImGui::TextUnformatted(size_of(l.bytes).c_str());
            ImGui::SameLine(260.f);
            ImGui::TextUnformatted(name_of(l).c_str());
            if (ImGui::IsItemHovered()) {
                std::string t;
                for (const auto& p : l.paths) {
                    const auto u = p.u8string();
                    t += std::string(u.begin(), u.end()) + "\n";
                }
                ImGui::SetTooltip("%s", t.c_str());
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::EndDisabled();
    if (go >= 0) {
        d.ask = -1;
        d.del = std::async(std::launch::async, [l = d.list[static_cast<std::size_t>(go)], root = omsi_root_for_merge()] { return rg::delete_leftover(root, l); });
        d.list.clear();
    }
    ImGui::End();
}

} // namespace omsi::ui::map_hub
