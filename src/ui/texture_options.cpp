#include "ui/texture_options.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>

#include <cctype>
#include <chrono>
#include <cstdio>
#include <future>
#include <string>
#include <vector>
#include "routegen/ai_source.hpp"
#include "routegen/city_models.hpp"
#include "routegen/omsi_textures.hpp"
#include "routegen/spline_pack.hpp"
#include "omsi/path_utf8.hpp"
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

bool draw_drive_side(int& side) {
    using i18n::tr_lit;
    const char* const names[] = {tr_lit("El del lugar"), tr_lit("Por la derecha"), tr_lit("Por la izquierda")};
    side = (std::clamp)(side, 0, 2);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Sentido del tránsito"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth((std::min)(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 13.f));
    const bool changed = ImGui::Combo("##drive_side", &side, names, 3);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("De qué lado se maneja. Las calles de una mano quedan con su sentido real."));
    return changed;
}

bool draw_spline_pack(const std::filesystem::path& root, std::string& pack) {
    using i18n::tr_lit;
    static std::filesystem::path s_root; // (read apart, as the maps below)
    static std::future<std::vector<std::string>> s_reading;
    static std::vector<std::string> s_packs;
    if (s_root != root && !s_reading.valid()) s_root = root, s_reading = std::async(std::launch::async, [root] { return routegen::spline_packs(root); });
    if (s_reading.valid() && s_reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) s_packs = s_reading.get();
    bool changed = false;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Asfalto y líneas"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.f);
    std::vector<std::string> mine; // (those chosen, the first one first)
    for (std::size_t a = 0; a < pack.size();) {
        const auto b = (std::min)(pack.find('|', a), pack.size());
        if (b > a) mine.push_back(pack.substr(a, b - a));
        a = b + 1;
    }
    std::string shown;
    for (const auto& m : mine) shown += (shown.empty() ? "" : ", ") + m;
    if (ImGui::BeginCombo("##spline_pack", mine.empty() ? tr_lit("Los de Feditor") : (std::string(tr_lit("Del pack: ")) + shown).c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable(tr_lit("Los de Feditor"), mine.empty())) pack.clear(), changed = true;
        for (const auto& p : s_packs) {
            const auto it = std::find(mine.begin(), mine.end(), p);
            const std::string row = (it == mine.end() ? std::string() : std::to_string(it - mine.begin() + 1) + ". ") + p + "###" + p;
            if (!ImGui::Selectable(row.c_str(), it != mine.end(), ImGuiSelectableFlags_NoAutoClosePopups)) continue;
            if (it == mine.end()) mine.push_back(p);
            else mine.erase(it);
            pack.clear(), changed = true;
            for (const auto& m : mine) pack += (pack.empty() ? "" : "|") + m;
            break;
        }
        if (s_reading.valid()) ImGui::TextDisabled("%s", tr_lit("Leyendo..."));
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Usa las calles de un pack de splines instalado, donde tenga una con los mismos carriles. El resto y los cruces van con el dibujo de Feditor."));
    ImGui::TextDisabled("%s", tr_lit("Podés marcar varios: se usan en el orden en que los marcás."));
    return changed;
}

bool draw_own_pictures(const std::filesystem::path& root, std::string& walk, float& walk_m, std::string& rail) {
    using i18n::tr_lit;
    bool changed = false;
    const auto row = [&](const char* id, const char* label, const char* usual, const char* tip, std::string& file) {
        ImGui::PushID(id);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine();
        const float x = file.empty() ? 0.f : ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x;
        const std::string name = file.empty() ? std::string(usual) : path_utf8(std::filesystem::u8path(file).filename());
        if (ImGui::Button((name + "###file").c_str(), ImVec2((std::max)(ImGui::GetFontSize() * 4.f, ImGui::GetContentRegionAvail().x - x), 0.f))) {
            wchar_t picked[MAX_PATH * 4]{};
            const std::wstring from = (root / "Texture").wstring();
            OPENFILENAMEW o{};
            o.lStructSize = sizeof(o);
            o.hwndOwner = GetActiveWindow();
            o.lpstrFilter = L"*.png; *.jpg; *.bmp; *.tga; *.dds\0*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.dds\0";
            o.lpstrFile = picked;
            o.nMaxFile = MAX_PATH * 4;
            o.lpstrInitialDir = from.c_str();
            o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&o)) {
                const std::filesystem::path f = picked;
                const auto rel = f.lexically_relative(root); // (from the game's folder where it is in it: the map may go to another computer)
                file = path_utf8(rel.empty() || *rel.begin() == ".." ? f : rel), changed = true;
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        if (!file.empty()) {
            ImGui::SameLine();
            if (ImGui::Button("X", ImVec2(ImGui::GetFrameHeight(), 0.f))) file.clear(), changed = true;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", usual);
        }
        ImGui::PopID();
    };
    row("walk", tr_lit("Veredas"), tr_lit("Las del lugar"), tr_lit("Una imagen tuya para todas las veredas. Tiene que repetirse sin que se note la unión."), walk);
    if (!walk.empty()) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.f);
        changed |= ImGui::SliderFloat("##walk_m", &walk_m, 0.5f, 8.f, "%.1f m");
        ImGui::SameLine();
        ImGui::TextUnformatted(tr_lit("de vereda por imagen"));
    }
    row("rail", tr_lit("Barandas"), tr_lit("Las del lugar"), tr_lit("Una imagen tuya para las barandas: 2 m de largo, con lo hueco transparente (.png, .tga o .dds)."), rail);
    return changed;
}

bool draw_decor(int& decor) {
    using i18n::tr_lit;
    const char* names[3] = {tr_lit("Nada"), tr_lit("Normal"), tr_lit("Mucho")};
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Decoración y fondos"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth((std::min)(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 11.f));
    const bool changed = ImGui::Combo("##decor", &decor, names, 3);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr_lit("Puentes con sus torres y cables, estaciones, monumentos, campanarios, molinos y lo que se ve a lo lejos, más allá de las calles del mapa. Sale de lo que figura en OpenStreetMap. Mucho llega más lejos y baja más los fps."));
    return changed;
}

bool draw_train_source(const std::filesystem::path& root, std::string& train, std::string& tram, bool& metro, std::string& metro_train) {
    using i18n::tr_lit;
    static std::filesystem::path s_root;
    static std::future<std::vector<routegen::TrainFile>> s_reading;
    static std::vector<routegen::TrainFile> s_all;
    if (s_root != root && !s_reading.valid()) s_root = root, s_reading = std::async(std::launch::async, [root] { return routegen::installed_trains(root); });
    if (s_reading.valid() && s_reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) s_all = s_reading.get();
    const auto shown = [](const std::string& f) { // ("Trains\\S-Bahn.zug": "S-Bahn")
        const auto a = f.find('\\');
        const std::string n = a == std::string::npos ? f : f.substr(a + 1);
        return n.size() > 4 ? n.substr(0, n.size() - 4) : n;
    };
    bool changed = false;
    const auto pick = [&](const char* id, const char* label, std::string& file) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine();
        ImGui::SetNextItemWidth((std::min)(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 17.f));
        if (ImGui::BeginCombo(id, file.empty() ? tr_lit("Sin trenes") : shown(file).c_str(), ImGuiComboFlags_HeightLarge)) {
            if (ImGui::Selectable(tr_lit("Sin trenes"), file.empty())) file.clear(), changed = true;
            if (s_reading.valid()) ImGui::TextDisabled("%s", tr_lit("Leyendo..."));
            else if (s_all.empty()) ImGui::TextDisabled("%s", tr_lit("No hay trenes instalados en OMSI 2."));
            for (const auto& t : s_all)
                if (ImGui::Selectable((shown(t.file) + "  (" + std::to_string(t.cars) + ")###" + t.file).c_str(), t.file == file)) file = t.file, changed = true;
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("Uno de los trenes o tranvías que tenés instalados (carpeta Trains), entre paréntesis sus vagones. Pasa por las vías del mapa todo el día, sin parar en las estaciones."));
    };
    pick("##train", tr_lit("Trenes"), train);
    pick("##tram", tr_lit("Tranvías"), tram);
    changed |= ImGui::Checkbox(tr_lit("Subtes"), &metro);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr_lit("Los subtes que figuran en OpenStreetMap: túneles con sus desvíos, estaciones con andenes, gente y escaleras mecánicas, y bocas en la calle donde hay lugar."));
    if (metro) {
        ImGui::SameLine();
        pick("##metro", tr_lit("Trenes del subte"), metro_train);
    }
    return changed;
}

void draw_city_models(const std::filesystem::path& root) {
    using i18n::tr_lit;
    if (ImGui::SmallButton(tr_lit("Edificios CityGML propios"))) {
        const auto dir = routegen::city_models_folder(root);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.f);
        ImGui::TextUnformatted(tr_lit("Donde el país publica sus edificios medidos se bajan solos. Si tu ciudad está en awesome-citygml y no salió, dejá su archivo .gml o .zip en esta carpeta y generá el mapa de nuevo."));
        ImGui::TextUnformatted(tr_lit("Si trae las texturas de los edificios (LOD2), también se usan."));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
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
