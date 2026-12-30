#include "ui/house_options.hpp"

#include "omsi/route_map_gen.hpp"
#include "routegen/city_models.hpp"
#include "ui/i18n.hpp"

#include <imgui.h>

namespace omsi::ui {
namespace {

void hint(const char* text) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

} // namespace

bool draw_house_options(routegen::Options& opt) {
    using i18n::tr_lit;
    bool changed = false;
    ImGui::BeginDisabled(!opt.buildings);
    changed |= ImGui::Checkbox(tr_lit("Casas optimizadas"), &opt.slim_houses);
    hint(tr_lit("Sólo hace las paredes que se ven desde las calles del mapa: menos vértices y más fps. Si después editás el mapa y "
                "agregás calles atrás, esas casas no tienen pared de ese lado."));
    ImGui::BeginDisabled(!opt.slim_houses);
    ImGui::Indent();
    changed |= ImGui::Checkbox(tr_lit("Dejar los techos"), &opt.keep_roofs);
    ImGui::Unindent();
    hint(tr_lit("Con techo las sombras salen enteras y las casas se ven bien desde arriba. Sin techo pesan todavía menos, pero desde "
                "un puente o en el editor se ven huecas."));
    ImGui::EndDisabled();
    changed |= ImGui::Checkbox(tr_lit("Texturas reales de los edificios"), &opt.real_skins);
    hint(tr_lit("Donde el país fotografió sus edificios (Japón, o los archivos que dejes en la carpeta CityGML), Feditor baja sus texturas solo y los pone con su forma y sus fachadas verdaderas. Ocupan más disco y tardan un poco más. Donde no hay, van las fachadas de siempre."));
    ImGui::EndDisabled();
    if (opt.buildings && opt.real_skins && !opt.lines.empty() && routegen::city_pictures(opt.lines[0].lat, opt.lines[0].lon)) {
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(ImVec4(0.45f, 0.80f, 0.50f, 1.f), "%s", tr_lit("Esta zona tiene texturas reales de edificios: se bajan solas al generar el mapa."));
        ImGui::PopTextWrapPos();
    }
    return changed;
}

} // namespace omsi::ui
