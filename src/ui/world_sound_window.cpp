#include "omsi/sound/world_sound_window.hpp"
#include "ui/i18n.hpp"

#include <imgui.h>

namespace omsi::sound {

int draw_world_sound_window(WorldSoundUi& s, int candidates, int live_objects, int live_voices) {
    int result = kWorldSoundUnchanged;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + 16.f, vp->WorkPos.y + vp->WorkSize.y - 150.f),
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(260.f, 0.f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(omsi::ui::i18n::tr_lit("Sonido 3D##world_sound"))) {
        if (ImGui::Checkbox(omsi::ui::i18n::tr_lit("Activar sonido"), &s.enabled))
            result |= kWorldSoundChanged | kWorldSoundCommit;
        if (ImGui::SliderFloat(omsi::ui::i18n::tr_lit("Volumen"), &s.volume_pct, 0.f, 100.f, "%.0f %%")) result |= kWorldSoundChanged;
        if (ImGui::IsItemDeactivatedAfterEdit()) result |= kWorldSoundCommit;
        ImGui::Separator();
        ImGui::TextDisabled(omsi::ui::i18n::tr_lit("Objetos con sonido: %d"), candidates);
        ImGui::TextDisabled(omsi::ui::i18n::tr_lit("En rango: %d  Voces: %d"), live_objects, live_voices);
    }
    ImGui::End();
    return result;
}

} // namespace omsi::sound
