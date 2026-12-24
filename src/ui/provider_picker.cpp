#include "omsi/geo_providers.hpp"

#include "ui/i18n.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <map>
#include <string>

namespace omsi::ui {
namespace {

using i18n::tr_lit;

// (the key is read from its file: once a second)
bool key_missing(const map::AerialSource& s) {
    if (s.key == map::AerialKey::None) return false;
    static std::map<int, std::pair<double, bool>> seen;
    auto& e = seen.try_emplace(static_cast<int>(s.id), -10.0, true).first->second;
    if (ImGui::GetTime() - e.first > 1.0) e = {ImGui::GetTime(), map::aerial_key_saved(s.id).empty()};
    return e.second;
}

} // namespace

bool draw_aerial_picker(const char* id, map::SatelliteProvider& p) {
    bool changed = false;
    if (ImGui::BeginCombo(id, map::satellite_provider_label(p))) {
        for (const auto& s : map::aerial_sources()) {
            if (!s.whole_maps) continue;
            std::string t = map::satellite_provider_label(s.id);
            if (s.id == map::SatelliteProvider::GoogleMtSatellite) t += std::string("  ·  ") + tr_lit("recomendado");
            if (key_missing(s)) t += std::string("  ·  ") + tr_lit("falta la clave");
            if (ImGui::Selectable((t + "###" + std::to_string(static_cast<int>(s.id))).c_str(), s.id == p) && s.id != p) p = s.id, changed = true;
        }
        ImGui::EndCombo();
    }
    const auto* src = map::aerial_source(p);
    ImGui::PushTextWrapPos(0.f);
    if (src && src->unofficial)
        ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Acceso no oficial: los términos de su dueño no lo permiten. Usalo bajo tu responsabilidad."));
    if (src && key_missing(*src))
        ImGui::TextColored(theme::rgb(theme::danger), "%s", tr_lit("Falta la clave: sin ella el mapa sale sin fotos. Se carga en la página Tile, Origen geografico y mapas."));
    ImGui::PopTextWrapPos();
    return changed;
}

} // namespace omsi::ui
