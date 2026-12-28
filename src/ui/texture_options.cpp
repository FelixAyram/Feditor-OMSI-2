#include "ui/texture_options.hpp"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <future>
#include <string>
#include <vector>
#include "routegen/ai_source.hpp"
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

bool draw_street_paint(int& paint) {
    using i18n::tr_lit;
    const char* const names[] = {tr_lit("Del lugar"), tr_lit("Británico")};
    paint = (std::clamp)(paint, 0, 1);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Calles"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth((std::min)(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 13.f));
    const bool changed = ImGui::Combo("##street_paint", &paint, names, 2);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Cómo se pintan calles, cruces y paradas. En el Reino Unido el estilo británico se pone solo."));
    return changed;
}

bool draw_ai_source(const std::filesystem::path& root, std::string& map, std::string& depot) {
    using i18n::tr_lit;
    // (read apart: a folder of hundreds of maps on a slow disk)
    static std::filesystem::path s_root;
    static std::future<std::vector<std::string>> s_reading;
    static std::vector<std::string> s_maps;
    static std::string s_of;
    static std::future<routegen::AiSource> s_looking;
    static routegen::AiSource s_src;
    static bool s_known = false;
    const auto done = [](auto& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    if (s_root != root && !s_reading.valid()) s_root = root, s_reading = std::async(std::launch::async, [root] { return routegen::ai_source_maps(root); });
    if (done(s_reading)) s_maps = s_reading.get();
    if (!map.empty() && s_of != map && !s_looking.valid()) s_of = map, s_known = false, s_looking = std::async(std::launch::async, [root, m = map] { return routegen::read_ai_source(root, m); });
    if (done(s_looking)) s_src = s_looking.get(), s_known = true;
    const bool ready = s_known && s_of == map;
    bool changed = false;
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::BeginCombo("##ai_map", map.empty() ? tr_lit("Tránsito: el de siempre") : (std::string(tr_lit("Tránsito de: ")) + map).c_str(), ImGuiComboFlags_HeightLarge)) {
        static char s_find[64]{};
        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##ai_find", tr_lit("Buscar mapa"), s_find, sizeof(s_find));
        const auto low = [](std::string t) {
            for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return t;
        };
        const std::string need = low(s_find);
        if (need.empty() && ImGui::Selectable(tr_lit("Tránsito: el de siempre"), map.empty())) map.clear(), depot.clear(), changed = true;
        for (const auto& m : s_maps)
            if ((need.empty() || low(m).find(need) != std::string::npos) && ImGui::Selectable(m.c_str(), m == map)) map = m, depot = "*", changed = true;
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Usa los autos y los buses de otro mapa que tengas instalado, por ejemplo los de London en una línea inglesa."));
    if (map.empty()) return changed;
    if (!ready) {
        ImGui::TextDisabled("%s", tr_lit("Leyendo..."));
        return changed;
    }
    const std::string shown = depot.empty() ? tr_lit("Buses: el elegido arriba") : depot == "*" ? tr_lit("Buses: todos los depósitos") : tr_lit("Buses: ") + depot;
    ImGui::SetNextItemWidth(-1.f);
    if (!s_src.depots.empty() && ImGui::BeginCombo("##ai_depot", shown.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable(tr_lit("Buses: el elegido arriba"), depot.empty())) depot.clear(), changed = true;
        if (ImGui::Selectable(tr_lit("Buses: todos los depósitos"), depot == "*")) depot = "*", changed = true;
        int k = 0;
        for (const auto& d : s_src.depots) {
            const std::string name = routegen::ansi_text(d.name);
            ImGui::PushID(k++);
            if (ImGui::Selectable(name.c_str(), depot == name)) depot = name, changed = true;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    char b[200];
    std::snprintf(b, sizeof(b), tr_lit("%d autos y %d depósitos. No instalados: %d"), static_cast<int>(s_src.cars.size()), static_cast<int>(s_src.depots.size()), s_src.missing);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextDisabled("%s", b);
    ImGui::PopTextWrapPos();
    return changed;
}

} // namespace omsi::ui
