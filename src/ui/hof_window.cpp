// "Generar archivo .hof": the depot file of a map (destinations, stops and routes for the IBIS and the signs) made by itself
// out of its timetable, looked over, kept in <OMSI>\HOFS and put into the buses one drives. The buses that only drive
// themselves and the cars are told apart (omsi/tt_hof.hpp) and left out unless ticked by hand.
#include "omsi/map_create.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/tt_hof.hpp"
#include "ui/i18n.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <future>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
using i18n::tr_lit;

namespace {

struct Read { // what a map's timetable gives, and what there is already for it
    bool ok = false;
    tt::HofMap map;
    std::vector<tt::HofBase> bases;
    std::vector<tt::HofFolder> announcements, blinds;
};
struct HofState {
    bool open = false, focus = false;
    std::vector<map::MapSummary> maps;
    int map_at = -1;
    std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
    std::future<Read> reading;
    Read got;
    int base_at = -1; // in got.bases, -1: from the timetable alone
    std::string announcements, blinds; // "" as they are in the base file
    std::future<tt::Hof> making;
    bool made = false, again = false;
    tt::Hof hof;
    std::vector<std::string> wrong;
    char name[96]{}, file[96]{}, filter[64]{};
    std::string said;
    bool said_bad = false;
    // the buses
    bool installing = false; // that page is shown
    std::future<std::vector<tt::VehicleDir>> looking;
    std::vector<tt::VehicleDir> vehicles;
    std::vector<char> ticked;
    char bus_filter[64]{};
    bool replace = false, show_rest = false;
    std::vector<fs::path> hofs; // the files of <OMSI>\HOFS
    std::vector<char> hof_ticked;
    std::future<tt::HofInstall> install;
};
HofState& hs() {
    static HofState s;
    return s;
}
template <class T>
bool ready(std::future<T>& f) {
    return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}
std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return {reinterpret_cast<const char*>(s.data()), s.size()};
}
fs::path from_u8(const std::string& s) { return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size())); }
fs::path store() { return omsi_root_for_merge() / "HOFS"; }

bool has(const std::string& text, const char* what) {
    if (!what[0]) return true;
    const auto low = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    std::string a, b;
    for (const char c : text) a += low(static_cast<unsigned char>(c));
    for (const char* p = what; *p; ++p) b += low(static_cast<unsigned char>(*p));
    return a.find(b) != std::string::npos;
}

void read_map() {
    auto& s = hs();
    s.stop->store(true);
    s.stop = std::make_shared<std::atomic<bool>>(false);
    s.got = {};
    s.made = false;
    s.wrong.clear();
    s.said.clear();
    s.announcements.clear();
    s.blinds.clear();
    if (s.map_at < 0 || s.map_at >= static_cast<int>(s.maps.size())) return;
    s.reading = std::async(std::launch::async, [dir = s.maps[static_cast<std::size_t>(s.map_at)].dir, root = omsi_root_for_merge(), stop = s.stop] {
        Read r;
        r.ok = tt::read_hof_map(dir, r.map);
        if (!r.ok || *stop) return r;
        r.announcements = tt::find_announcements(root, r.map);
        r.blinds = tt::find_blinds(root, r.map);
        // one of each name (the same file lies in every bus' folder)
        for (auto& b : tt::find_hof_bases(root, r.map, *stop))
            if (std::none_of(r.bases.begin(), r.bases.end(), [&](const tt::HofBase& o) { return o.name == b.name && o.known == b.known; })) r.bases.push_back(std::move(b));
        return r;
    });
}

void make() {
    auto& s = hs();
    if (s.making.valid()) {
        s.again = true;
        return;
    }
    const fs::path base = s.base_at >= 0 ? s.got.bases[static_cast<std::size_t>(s.base_at)].file : fs::path{};
    s.making = std::async(std::launch::async, [map = s.got.map, base, root = omsi_root_for_merge(), an = s.announcements, bl = s.blinds] {
        tt::Hof b;
        const bool has_base = !base.empty() && tt::read_hof(base, b);
        return tt::suggest_hof(root, map, has_base ? &b : nullptr, an, bl);
    });
}

void set_text(char* to, std::size_t n, const std::string& s) { std::snprintf(to, n, "%s", s.c_str()); }

// a cell of the tables below: the text in the file's own letters
bool cell(const char* id, std::string& ansi, float width = -FLT_MIN) {
    char b[160];
    set_text(b, sizeof(b), tt::hof_utf8(ansi));
    ImGui::SetNextItemWidth(width);
    if (!ImGui::InputText(id, b, sizeof(b))) return false;
    ansi = tt::hof_ansi(b);
    return true;
}

void list_store() {
    auto& s = hs();
    const auto old = s.hofs;
    const auto tick = s.hof_ticked;
    s.hofs.clear();
    s.hof_ticked.clear();
    std::error_code ec;
    for (fs::directory_iterator it(store(), ec), e; !ec && it != e; it.increment(ec)) {
        auto x = it->path().extension().wstring();
        for (auto& c : x) c = static_cast<wchar_t>(std::towlower(c));
        if (x == L".hof") s.hofs.push_back(it->path());
    }
    std::sort(s.hofs.begin(), s.hofs.end());
    for (const auto& f : s.hofs) {
        const auto it = std::find(old.begin(), old.end(), f);
        s.hof_ticked.push_back(it != old.end() ? tick[static_cast<std::size_t>(it - old.begin())] : 0);
    }
}

void open_install(const fs::path& hof) {
    auto& s = hs();
    s.installing = true;
    list_store();
    for (std::size_t i = 0; i < s.hofs.size(); ++i)
        if (s.hofs[i] == hof) s.hof_ticked[i] = 1;
    if (s.vehicles.empty() && !s.looking.valid())
        s.looking = std::async(std::launch::async, [root = omsi_root_for_merge()] {
            const std::atomic<bool> never{false};
            return tt::find_vehicles(root, never);
        });
}

// writes the file into <OMSI>\HOFS; empty: not possible (said)
fs::path keep() {
    auto& s = hs();
    std::string f = s.file;
    for (char& c : f)
        if (std::strchr("<>:\"/\\|?*", c)) c = '_';
    while (!f.empty() && (f.back() == ' ' || f.back() == '.')) f.pop_back();
    if (f.empty()) f = "mapa";
    const fs::path out = store() / (from_u8(f).wstring() + L".hof");
    if (!tt::write_hof(s.hof, out, true)) {
        s.said = tr_lit("No se pudo escribir el archivo: ") + u8(out);
        s.said_bad = true;
        return {};
    }
    s.said = tr_lit("Guardado: ") + u8(out);
    s.said_bad = false;
    return out;
}

void folder_combo(const char* label, const char* id, const std::vector<tt::HofFolder>& all, std::string& chosen, std::size_t global) {
    auto& s = hs();
    const std::string now = global < s.hof.globals.size() ? tt::hof_utf8(s.hof.globals[global]) : "";
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(190.f);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::BeginCombo(id, now.empty() ? "-" : now.c_str())) return;
    if (all.empty()) ImGui::TextDisabled("%s", tr_lit("Ninguna carpeta tiene nombres de este mapa"));
    for (const auto& f : all) {
        const std::string t = tt::hof_utf8(f.name) + "  (" + std::to_string(f.matches) + ")";
        if (ImGui::Selectable(t.c_str(), f.name == chosen)) chosen = f.name, make();
    }
    ImGui::EndCombo();
}

void draw_termini() {
    auto& s = hs();
    if (!ImGui::BeginTable("##termini", 6, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable, ImVec2(0.f, 0.f))) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(tr_lit("Código"), ImGuiTableColumnFlags_WidthFixed, 62.f);
    ImGui::TableSetupColumn(tr_lit("Destino"), ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn("IBIS", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn(tr_lit("Frente, línea 1"), ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn(tr_lit("Frente, línea 2"), ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn(tr_lit("Costado"), ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableHeadersRow();
    bool changed = false;
    for (std::size_t i = 0; i < s.hof.termini.size(); ++i) {
        auto& t = s.hof.termini[i];
        if (!has(tt::hof_utf8(t.ident), s.filter)) continue;
        if (t.text.size() < 4) t.text.resize(4);
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (int c = t.code; ImGui::InputInt("##code", &c, 0, 0) && c >= 0 && c < 10000) {
            for (auto& r : s.hof.trips) // (its routes go on leading to it)
                if (r.terminus == t.code) r.terminus = c;
            t.code = c;
            changed = true;
        }
        ImGui::TableNextColumn(); // (the timetable's name for it: not to be changed)
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tt::hof_utf8(t.ident).c_str());
        for (std::size_t k = 0; k < 4; ++k) {
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(k));
            changed |= cell("##t", t.text[k]);
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (changed) s.wrong = tt::check_hof(s.hof);
}

void draw_routes() {
    auto& s = hs();
    if (!ImGui::BeginTable("##routes", 5, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable, ImVec2(0.f, 0.f))) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(tr_lit("Código"), ImGuiTableColumnFlags_WidthFixed, 78.f);
    ImGui::TableSetupColumn(tr_lit("Línea"), ImGuiTableColumnFlags_WidthFixed, 78.f);
    ImGui::TableSetupColumn(tr_lit("Recorrido"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn(tr_lit("Destino"), ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn(tr_lit("Paradas"), ImGuiTableColumnFlags_WidthFixed, 62.f);
    ImGui::TableHeadersRow();
    bool changed = false;
    for (std::size_t i = 0; i < s.hof.trips.size(); ++i) {
        auto& t = s.hof.trips[i];
        if (!has(tt::hof_utf8(t.name + " " + t.line), s.filter)) continue;
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (int c = t.code; ImGui::InputInt("##code", &c, 0, 0) && c >= 0) t.code = c, changed = true;
        ImGui::TableNextColumn();
        changed |= cell("##line", t.line);
        ImGui::TableNextColumn();
        changed |= cell("##name", t.name);
        ImGui::TableNextColumn();
        const auto d = std::find_if(s.hof.termini.begin(), s.hof.termini.end(), [&](const tt::HofTerminus& x) { return x.code == t.terminus; });
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##to", d != s.hof.termini.end() ? tt::hof_utf8(d->ident).c_str() : "?")) {
            for (std::size_t k = 0; k < s.hof.termini.size(); ++k) {
                ImGui::PushID(static_cast<int>(k));
                if (ImGui::Selectable(tt::hof_utf8(s.hof.termini[k].ident).c_str(), s.hof.termini[k].code == t.terminus)) t.terminus = s.hof.termini[k].code, changed = true;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", static_cast<int>(t.stops.size()));
        if (ImGui::IsItemHovered() && !t.stops.empty()) {
            std::string all;
            for (const auto& q : t.stops) all += tt::hof_utf8(q) + "\n";
            all.pop_back();
            ImGui::SetTooltip("%s", all.c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (changed) s.wrong = tt::check_hof(s.hof);
}

void draw_stops() {
    auto& s = hs();
    if (!ImGui::BeginTable("##stops", 4, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable, ImVec2(0.f, 0.f))) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(tr_lit("Parada"), ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn("IBIS", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn(tr_lit("Interior, línea 1"), ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn(tr_lit("Interior, línea 2"), ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableHeadersRow();
    ImGuiListClipper clip; // (a city's file has hundreds)
    std::vector<std::size_t> shown;
    for (std::size_t i = 0; i < s.hof.stops.size(); ++i)
        if (has(tt::hof_utf8(s.hof.stops[i].ident), s.filter)) shown.push_back(i);
    clip.Begin(static_cast<int>(shown.size()));
    while (clip.Step())
        for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
            const std::size_t i = shown[static_cast<std::size_t>(r)];
            auto& t = s.hof.stops[i];
            if (t.text.size() < 3) t.text.resize(3);
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(tt::hof_utf8(t.ident).c_str());
            for (std::size_t k = 0; k < 3; ++k) {
                ImGui::TableNextColumn();
                ImGui::PushID(static_cast<int>(k));
                (void)cell("##t", t.text[k]);
                ImGui::PopID();
            }
            ImGui::PopID();
        }
    ImGui::EndTable();
}

void draw_said() {
    auto& s = hs();
    if (s.said.empty()) return;
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextColored(theme::rgb(s.said_bad ? theme::danger : theme::success), "%s", s.said.c_str());
    ImGui::PopTextWrapPos();
}

bool main_button(const char* t) {
    ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent_lo));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(theme::accent_hi));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::crust));
    const bool on = ImGui::Button(t);
    ImGui::PopStyleColor(3);
    return on;
}

void draw_map_page() {
    auto& s = hs();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Mapa"));
    ImGui::SameLine(190.f);
    ImGui::SetNextItemWidth(-FLT_MIN);
    const auto title = [&](const map::MapSummary& m) { return m.friendly.empty() || m.friendly == m.folder ? m.folder : m.friendly + "  (" + m.folder + ")"; };
    if (ImGui::BeginCombo("##map", s.map_at >= 0 ? title(s.maps[static_cast<std::size_t>(s.map_at)]).c_str() : tr_lit("Elegí un mapa"), ImGuiComboFlags_HeightLarge)) {
        for (int i = 0; i < static_cast<int>(s.maps.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(title(s.maps[static_cast<std::size_t>(i)]).c_str(), i == s.map_at)) s.map_at = i, read_map();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (s.map_at < 0) return;
    if (s.reading.valid()) {
        ImGui::Spacing();
        ImGui::TextUnformatted(tr_lit("Leyendo los horarios del mapa y buscando archivos que ya lo conozcan…"));
        return;
    }
    if (!s.got.ok) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Este mapa no tiene horarios con recorridos (carpeta TTData): el .hof se arma con ellos."));
        ImGui::PopTextWrapPos();
        return;
    }
    if (!s.made) {
        ImGui::Spacing();
        ImGui::TextUnformatted(tr_lit("Armando el .hof…"));
        return;
    }
    const auto base_name = [&](int i) {
        if (i < 0) return std::string(tr_lit("Nuevo, desde los horarios del mapa"));
        const auto& b = s.got.bases[static_cast<std::size_t>(i)];
        char t[260];
        const int all = static_cast<int>(s.got.map.stops.size() + s.got.map.termini.size());
        std::snprintf(t, sizeof(t), tr_lit("%s: ya tiene %d de %d nombres"), tt::hof_utf8(b.name).c_str(), b.known, all);
        return std::string(t);
    };
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Partir de"));
    ImGui::SameLine(190.f);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##base", base_name(s.base_at).c_str())) {
        for (int i = -1; i < static_cast<int>(s.got.bases.size()) && i < 40; ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(base_name(i).c_str(), i == s.base_at)) s.base_at = i, s.announcements.clear(), s.blinds.clear(), make();
            if (i >= 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", u8(s.got.bases[static_cast<std::size_t>(i)].file).c_str());
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("De un .hof que ya conoce el mapa se conservan sus textos y códigos; solo se agrega lo que falte."));
    folder_combo(tr_lit("Anuncios de paradas"), "##ann", s.got.announcements, s.announcements, 0);
    folder_combo(tr_lit("Carteles de rollo"), "##blind", s.got.blinds, s.blinds, 1);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Nombre en el juego"));
    ImGui::SameLine(190.f);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##name", s.name, sizeof(s.name))) s.hof.name = tt::hof_ansi(s.name), s.wrong = tt::check_hof(s.hof);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Es la terminal que se elige al poner el bus. Si no es la que pide el mapa, los horarios no la encuentran."));
    if (!s.got.map.depots.empty() && std::find(s.got.map.depots.begin(), s.got.map.depots.end(), s.hof.name) == s.got.map.depots.end()) {
        std::string all;
        for (const auto& d : s.got.map.depots) all += (all.empty() ? "" : ", ") + tt::hof_utf8(d);
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(theme::rgb(theme::muted), "%s %s", tr_lit("Los buses de IA del mapa usan la terminal:"), all.c_str());
        ImGui::PopTextWrapPos();
    }
    const auto c = s.hof.count();
    ImGui::Text(tr_lit("%d destinos · %d paradas · %d recorridos"), c.termini, c.stops, c.routes);
    if (!s.wrong.empty() && ImGui::CollapsingHeader((std::string(tr_lit("Para revisar")) + " (" + std::to_string(s.wrong.size()) + ")###wrong").c_str())) {
        ImGui::BeginChild("##wrong_list", ImVec2(0.f, (std::min)(110.f, 8.f + ImGui::GetTextLineHeightWithSpacing() * static_cast<float>(s.wrong.size()))));
        for (const auto& w : s.wrong) ImGui::TextColored(theme::rgb(theme::warning), "%s", w.c_str());
        ImGui::EndChild();
    }
    ImGui::SetNextItemWidth(220.f);
    ImGui::InputTextWithHint("##filter", tr_lit("Buscar…"), s.filter, sizeof(s.filter));
    const float foot = ImGui::GetFrameHeightWithSpacing() * 2.f + ImGui::GetTextLineHeightWithSpacing() * 2.f + 8.f;
    if (ImGui::BeginChild("##tables", ImVec2(0.f, (std::max)(120.f, ImGui::GetContentRegionAvail().y - foot))) && ImGui::BeginTabBar("##hof_tabs")) {
        if (ImGui::BeginTabItem(tr_lit("Destinos"))) draw_termini(), ImGui::EndTabItem();
        if (ImGui::BeginTabItem(tr_lit("Recorridos"))) draw_routes(), ImGui::EndTabItem();
        if (ImGui::BeginTabItem(tr_lit("Paradas"))) draw_stops(), ImGui::EndTabItem();
        ImGui::EndTabBar();
    }
    ImGui::EndChild();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Archivo"));
    ImGui::SameLine(190.f);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##file", s.file, sizeof(s.file));
    if (main_button(tr_lit("Guardar e instalar en los buses…")))
        if (const auto f = keep(); !f.empty()) open_install(f);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Guardar en la carpeta HOFS"))) (void)keep();
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Instalar otros…"))) open_install({});
    draw_said();
}

void draw_install_page() {
    auto& s = hs();
    if (ImGui::Button(tr_lit("Volver"))) {
        s.installing = false;
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Abrir la carpeta HOFS"))) {
        std::error_code ec;
        fs::create_directories(store(), ec);
        ShellExecuteW(nullptr, L"open", store().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Actualizar"))) list_store();
    ImGui::TextUnformatted(tr_lit("Archivos .hof para instalar"));
    ImGui::BeginChild("##hofs", ImVec2(0.f, 120.f), ImGuiChildFlags_Borders);
    if (s.hofs.empty()) ImGui::TextDisabled("%s", tr_lit("La carpeta HOFS está vacía."));
    for (std::size_t i = 0; i < s.hofs.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        bool on = s.hof_ticked[i] != 0;
        if (ImGui::Checkbox(u8(s.hofs[i].filename()).c_str(), &on)) s.hof_ticked[i] = on ? 1 : 0;
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (s.looking.valid()) {
        ImGui::TextUnformatted(tr_lit("Mirando qué vehículos son buses para manejar…"));
        return;
    }
    int buses = 0, on = 0, rest = 0;
    for (std::size_t i = 0; i < s.vehicles.size(); ++i) {
        (s.vehicles[i].kind == tt::VehicleKind::bus ? buses : rest) += 1;
        on += s.ticked[i] ? 1 : 0;
    }
    ImGui::Text(tr_lit("%d buses para manejar · %d de IA, autos y remolques, que no lo necesitan · %d elegidos"), buses, rest, on);
    const auto tick = [&](bool v) {
        for (std::size_t i = 0; i < s.vehicles.size(); ++i)
            if (s.vehicles[i].kind == tt::VehicleKind::bus && has(s.vehicles[i].name + " " + s.vehicles[i].model, s.bus_filter)) s.ticked[i] = v ? 1 : 0;
    };
    if (ImGui::Button(tr_lit("Todos los buses"))) tick(true);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Ninguno"))) std::fill(s.ticked.begin(), s.ticked.end(), char{0});
    ImGui::SameLine();
    ImGui::Checkbox(tr_lit("Mostrar también los de IA"), &s.show_rest);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##bus_filter", tr_lit("Buscar…"), s.bus_filter, sizeof(s.bus_filter));
    const float foot = ImGui::GetFrameHeightWithSpacing() * 2.f + ImGui::GetTextLineHeightWithSpacing() * 2.f + 8.f;
    if (ImGui::BeginTable("##buses", 4, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Borders,
                          ImVec2(0.f, (std::max)(140.f, ImGui::GetContentRegionAvail().y - foot)))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##on", ImGuiTableColumnFlags_WidthFixed, 28.f);
        ImGui::TableSetupColumn(tr_lit("Carpeta"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(tr_lit("Vehículo"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(tr_lit("Tipo"), ImGuiTableColumnFlags_WidthFixed, 74.f);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < s.vehicles.size(); ++i) {
            const auto& v = s.vehicles[i];
            if ((v.kind != tt::VehicleKind::bus && !s.show_rest && !s.ticked[i]) || !has(v.name + " " + v.model, s.bus_filter)) continue;
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool t = s.ticked[i] != 0;
            if (ImGui::Checkbox("##t", &t)) s.ticked[i] = t ? 1 : 0;
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(v.name.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(v.model.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(v.kind == tt::VehicleKind::bus ? tr_lit("Bus") : v.kind == tt::VehicleKind::ai ? tr_lit("IA") : tr_lit("Otro"));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Checkbox(tr_lit("Reemplazar los que ya estén con el mismo nombre (se guarda una copia .bak)"), &s.replace);
    const int files = static_cast<int>(std::count(s.hof_ticked.begin(), s.hof_ticked.end(), char{1}));
    char label[160];
    std::snprintf(label, sizeof(label), tr_lit("Instalar %d .hof en %d buses"), files, on);
    ImGui::BeginDisabled(s.install.valid() || !files || !on);
    if (main_button((std::string(label) + "###go").c_str())) {
        std::vector<fs::path> from, to;
        for (std::size_t i = 0; i < s.hofs.size(); ++i)
            if (s.hof_ticked[i]) from.push_back(s.hofs[i]);
        for (std::size_t i = 0; i < s.vehicles.size(); ++i)
            if (s.ticked[i]) to.push_back(s.vehicles[i].dir);
        s.said.clear();
        s.install = std::async(std::launch::async, [from, to, replace = s.replace] {
            tt::HofInstall r;
            for (const auto& f : from) {
                const auto q = tt::install_hof(f, to, replace);
                r.done += q.done, r.kept += q.kept, r.failed += q.failed;
            }
            return r;
        });
    }
    ImGui::EndDisabled();
    if (s.install.valid()) {
        ImGui::SameLine();
        ImGui::TextUnformatted(tr_lit("Copiando…"));
    }
    draw_said();
}

} // namespace

void open_hof_window() {
    auto& s = hs();
    s.open = s.focus = true;
    s.maps = map::list_omsi_maps(omsi_root_for_merge());
    const fs::path live = live_map_dir();
    const std::string want = live.empty() ? "" : u8(live.filename());
    const std::string had = s.got.ok ? u8(s.got.map.dir.filename()) : "";
    int at = -1, was = -1;
    for (int i = 0; i < static_cast<int>(s.maps.size()); ++i) {
        const auto& f = s.maps[static_cast<std::size_t>(i)].folder;
        if (f == want) at = i;
        if (f == had) was = i;
    }
    s.map_at = at >= 0 ? at : was;
    if (s.map_at < 0) {
        s.got = {}, s.made = false;
        return;
    }
    if (s.map_at != was) read_map();
}

void draw_hof_window() {
    auto& s = hs();
    if (ready(s.reading)) {
        s.got = s.reading.get();
        if (s.got.ok) {
            // the file the map asks for, or one that knows nearly all of it; else a new one, with the folders that fit it
            const int all = static_cast<int>(s.got.map.stops.size() + s.got.map.termini.size());
            s.base_at = -1;
            for (std::size_t i = 0; i < s.got.bases.size() && s.base_at < 0; ++i)
                if (const auto& b = s.got.bases[i]; b.known * 2 >= all && (b.same_name || b.known * 10 >= all * 9)) s.base_at = static_cast<int>(i);
            if (s.base_at < 0) {
                if (!s.got.announcements.empty() && s.got.announcements[0].matches * 3 >= static_cast<int>(s.got.map.stops.size())) s.announcements = s.got.announcements[0].name;
                if (!s.got.blinds.empty() && s.got.blinds[0].matches * 3 >= static_cast<int>(s.got.map.termini.size())) s.blinds = s.got.blinds[0].name;
            }
            make();
            set_text(s.file, sizeof(s.file), u8(s.got.map.dir.filename()));
        }
    }
    if (ready(s.making)) {
        s.hof = s.making.get();
        s.made = true;
        s.wrong = tt::check_hof(s.hof);
        set_text(s.name, sizeof(s.name), tt::hof_utf8(s.hof.name));
        if (s.again) s.again = false, make();
    }
    if (ready(s.looking)) {
        s.vehicles = s.looking.get();
        s.ticked.clear();
        for (const auto& v : s.vehicles) s.ticked.push_back(v.kind == tt::VehicleKind::bus ? 1 : 0);
    }
    if (ready(s.install)) {
        const auto r = s.install.get();
        char b[300];
        std::snprintf(b, sizeof(b), tr_lit("%d archivos copiados · %d ya estaban y se dejaron · %d no se pudieron copiar"), r.done, r.kept, r.failed);
        s.said = b;
        s.said_bad = r.failed > 0;
    }
    if (!s.open) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2((std::min)(860.f, vp->Size.x - 20.f), (std::min)(720.f, vp->Size.y - 40.f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(600.f, 460.f), ImVec2(FLT_MAX, FLT_MAX));
    if (std::exchange(s.focus, false)) ImGui::SetNextWindowFocus();
    if (ImGui::Begin((std::string(tr_lit("Generar archivo .hof")) + "###feditor_hof").c_str(), &s.open, ImGuiWindowFlags_NoCollapse)) {
        if (s.installing) draw_install_page();
        else draw_map_page();
    }
    ImGui::End();
}

} // namespace omsi::ui::map_hub
