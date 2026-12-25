#include "ui/texture_options.hpp"

#include "routegen/omsi_textures.hpp"
#include "ui/i18n.hpp"

#include <imgui.h>

#include <algorithm>

namespace omsi::ui {

bool draw_texture_source(int& source, const std::filesystem::path& omsi_root) {
    using i18n::tr_lit;
    const char* const names[] = {tr_lit("De la ciudad"), tr_lit("Del juego"), tr_lit("Mezcladas")};
    source = (std::clamp)(source, 0, 2);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Texturas"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth((std::min)(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 13.f));
    const bool changed = ImGui::Combo("##texture_source", &source, names, 3);
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.f);
        ImGui::TextUnformatted(tr_lit("Con qué se hacen las calzadas y veredas. De la ciudad: fotos de calles reales según el lugar. Del juego: las "
                                      "texturas que ya tenés en OMSI, las más parecidas en color. Mezcladas: las dos. La primera vez que se eligen las "
                                      "del juego hay que revisarlas, uno o dos minutos; después quedan anotadas."));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (changed && source != 0) routegen::start_game_textures(omsi_root);
    return changed;
}

} // namespace omsi::ui
