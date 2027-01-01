#include "ui/object_list_window.hpp"

#include "omsi/object_lists.hpp"
#include "omsi/route_map_gen.hpp"
#include "routegen/ai_source.hpp"
#include "ui/asset_search.hpp"
#include "ui/i18n.hpp"
#include "ui/map_editor_imgui_panel.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <functional>
#include <future>
#include <string>
#include <vector>

namespace omsi::ui {
namespace {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using i18n::tr_lit;

std::string utf8(const fs::path& p) {
    const auto u = p.u8string();
    return {u.begin(), u.end()};
}

void hint(const char* text) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

struct State {
    fs::path root;
    std::vector<std::string> names;
    bool read = false;
    rg::ObjectList edit; // the one in the window
    std::string was;     // its name when it was opened ("" = a new one)
    char name[64]{}, find[96]{}, map_find[64]{};
    int kind = 0;
    bool open = false, sure = false;
    std::vector<std::string> maps;
    std::future<std::vector<std::string>> reading_maps;
    std::future<rg::ObjectList> taking;
    std::string said;
    // what another map uses, to be ticked before any of it comes into the list
    bool picking = false;
    std::string from;
    rg::ObjectList found;
    std::array<std::vector<char>, rg::kObjectKinds> tick;
    std::string look; // the one shown in 3D
};
State& st() {
    static State s;
    return s;
}

template <class T> bool done(std::future<T>& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

const char* kind_name(int k) {
    const char* const n[rg::kObjectKinds] = {tr_lit("Faroles"), tr_lit("Árboles"), tr_lit("Casas"), tr_lit("Refugios"), tr_lit("Carteles de parada"), tr_lit("Bancos"), tr_lit("Tachos")};
    return n[k];
}

void open_window(const rg::ObjectList& l) {
    auto& s = st();
    s.edit = l;
    s.was = l.name;
    s.said.clear();
    s.from.clear();
    s.sure = s.picking = false;
    std::snprintf(s.name, sizeof(s.name), "%s", l.name.c_str());
    s.open = true;
}

void thumb_tip(const fs::path& sco) {
    if (!ImGui::IsItemHovered()) return;
    ImGui::BeginTooltip();
    draw_object_thumb(sco, st().root);
    ImGui::TextUnformatted(utf8(sco.lexically_relative(st().root)).c_str());
    ImGui::EndTooltip();
}

// the buttons with the kinds of objects, and how many there are of each
void kind_buttons(const std::function<std::string(int)>& count) {
    auto& s = st();
    for (int k = 0; k < rg::kObjectKinds; ++k) {
        const std::string b = std::string(kind_name(k)) + " (" + count(k) + ")###k" + std::to_string(k);
        const float w = ImGui::CalcTextSize(b.c_str(), nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2;
        if (k && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w < ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x) ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(k == s.kind ? ImGuiCol_ButtonActive : ImGuiCol_FrameBg));
        if (ImGui::Button(b.c_str())) s.kind = k;
        ImGui::PopStyleColor();
    }
}

// What was found in the other map: each with its box to tick and its picture; the one touched, in 3D beside them.
void draw_picking() {
    auto& s = st();
    ImGui::Text(tr_lit("Objetos de «%s»: marcá los que querés en tu lista."), s.from.c_str());
    kind_buttons([&](int k) {
        const auto& t = s.tick[static_cast<std::size_t>(k)];
        return std::to_string(std::count(t.begin(), t.end(), 1)) + "/" + std::to_string(t.size());
    });
    auto& v = s.found.of[static_cast<std::size_t>(s.kind)];
    auto& t = s.tick[static_cast<std::size_t>(s.kind)];
    if (ImGui::SmallButton(tr_lit("Marcar todos"))) std::fill(t.begin(), t.end(), 1);
    ImGui::SameLine();
    if (ImGui::SmallButton(tr_lit("Ninguno"))) std::fill(t.begin(), t.end(), 0);
    const float tall = (std::max)(120.f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 1.3f);
    const float wide = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.55f;
    ImGui::BeginChild("##found", ImVec2(wide, tall), ImGuiChildFlags_Borders);
    if (v.empty()) ImGui::TextDisabled("%s", tr_lit("Ese mapa no tiene objetos de este grupo."));
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(v.size()), 56.f + ImGui::GetStyle().ItemSpacing.y);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
            const auto& o = v[static_cast<std::size_t>(i)];
            ImGui::PushID(i);
            const ImVec2 at = ImGui::GetCursorPos();
            ImGui::SetNextItemAllowOverlap();
            if (ImGui::Selectable("##row", s.look == o.path, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.f, 56.f))) s.look = o.path;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", o.path.c_str());
            const float mid = at.y + (56.f - ImGui::GetFrameHeight()) * 0.5f;
            ImGui::SetCursorPos(ImVec2(at.x + 2.f, mid));
            bool on = t[static_cast<std::size_t>(i)] != 0;
            if (ImGui::Checkbox("##on", &on)) t[static_cast<std::size_t>(i)] = on, s.look = o.path;
            ImGui::SetCursorPos(ImVec2(at.x + ImGui::GetFrameHeight() + 10.f, at.y));
            draw_object_thumb(s.root / fs::u8path(o.path), s.root);
            ImGui::SetCursorPos(ImVec2(at.x + ImGui::GetFrameHeight() + 136.f, mid + ImGui::GetStyle().FramePadding.y));
            const auto cut = o.path.find_last_of("\\/");
            ImGui::TextUnformatted(o.path.c_str() + (cut == std::string::npos ? 0 : cut + 1));
            ImGui::SetCursorPos(at); // (an item of the row's height: the list is as long as its rows)
            ImGui::Dummy(ImVec2(1.f, 56.f));
            ImGui::PopID();
        }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##look", ImVec2(0.f, tall), ImGuiChildFlags_Borders);
    if (std::none_of(v.begin(), v.end(), [&](const auto& o) { return o.path == s.look; })) s.look = v.empty() ? std::string() : v.front().path;
    if (!s.look.empty()) {
        const ImVec2 room = ImGui::GetContentRegionAvail();
        draw_object_3d(s.root / fs::u8path(s.look), s.root, room.x, room.y - ImGui::GetTextLineHeightWithSpacing() * 2.f);
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted(s.look.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    int n = 0;
    for (const auto& k : s.tick) n += static_cast<int>(std::count(k.begin(), k.end(), 1));
    char b[120];
    std::snprintf(b, sizeof(b), tr_lit("Sumar los marcados (%d)"), n);
    ImGui::BeginDisabled(n == 0);
    if (ImGui::Button(b)) {
        for (std::size_t k = 0; k < s.tick.size(); ++k)
            for (std::size_t i = 0; i < s.tick[k].size(); ++i)
                if (s.tick[k][i]) s.edit.of[k].push_back(s.found.of[k][i]);
        std::snprintf(b, sizeof(b), tr_lit("Se sumaron %d objetos."), n);
        s.said = b;
        s.picking = false;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Cancelar"))) s.picking = false;
}

bool draw_window(rg::Options& opt) {
    auto& s = st();
    bool changed = false;
    const char* title = tr_lit("Lista de objetos");
    const std::string id = std::string(title) + "###object_list";
    if (s.open) ImGui::OpenPopup(id.c_str()), s.open = false;
    const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2((std::min)(screen.x * 0.92f, ImGui::GetFontSize() * 58.f), (std::min)(screen.y * 0.88f, ImGui::GetFontSize() * 40.f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetWorkCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(id.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) return false;

    if (done(s.taking)) {
        s.found = s.taking.get();
        std::size_t n = 0;
        s.kind = 0;
        for (int k = rg::kObjectKinds - 1; k >= 0; --k) { // (those the list has already are not offered)
            const auto i = static_cast<std::size_t>(k);
            auto& v = s.found.of[i];
            std::erase_if(v, [&](const auto& o) { return std::any_of(s.edit.of[i].begin(), s.edit.of[i].end(), [&](const auto& q) { return q.path == o.path; }); });
            s.tick[i].assign(v.size(), 1);
            if (!v.empty()) s.kind = k;
            n += v.size();
        }
        s.look.clear();
        s.picking = n > 0;
        s.said = n ? "" : tr_lit("Ese mapa no tiene objetos nuevos para sumar.");
    }

    if (s.picking) {
        draw_picking();
        ImGui::EndPopup();
        return false;
    }

    const float full = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(full * 0.45f);
    ImGui::InputTextWithHint("##name", tr_lit("Nombre de la lista (ej. Inglaterra)"), s.name, sizeof(s.name));
    ImGui::SameLine();
    ImGui::BeginDisabled(s.taking.valid());
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::BeginCombo("##take", s.taking.valid() ? tr_lit("Leyendo...") : tr_lit("Tomar los objetos de un mapa"), ImGuiComboFlags_HeightLarge)) {
        if (s.maps.empty() && !s.reading_maps.valid()) s.reading_maps = std::async(std::launch::async, [r = s.root] { return rg::ai_source_maps(r); });
        if (done(s.reading_maps)) s.maps = s.reading_maps.get();
        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##mf", tr_lit("Buscar mapa"), s.map_find, sizeof(s.map_find));
        const auto low = [](std::string t) {
            for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return t;
        };
        const std::string need = low(s.map_find);
        for (const auto& m : s.maps)
            if ((need.empty() || low(m).find(need) != std::string::npos) && ImGui::Selectable(m.c_str())) s.from = m, s.taking = std::async(std::launch::async, [r = s.root, m] { return rg::objects_of_map(r, m); });
        ImGui::EndCombo();
    }
    hint(tr_lit("Lee los objetos que usa un mapa que ya tenés, por ejemplo uno inglés, y los suma a la lista en su grupo."));
    ImGui::EndDisabled();
    if (!s.said.empty()) ImGui::TextDisabled("%s", s.said.c_str());

    kind_buttons([&](int k) { return std::to_string(s.edit.of[static_cast<std::size_t>(k)].size()); });
    auto& mine = s.edit.of[static_cast<std::size_t>(s.kind)];
    const bool houses = s.kind == static_cast<int>(rg::ObjectKind::house);
    if (houses) {
        ImGui::Checkbox(tr_lit("Usarlas también en lugar de las casas reales"), &s.edit.only_these_houses);
        hint(tr_lit("Sin marcar, las casas que están en el mapa salen con su forma real y las de la lista completan donde faltan. Marcado, van las de la lista también en su lugar."));
    }

    const float bottom = ImGui::GetFrameHeightWithSpacing() * 1.3f, half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    const float tall = (std::max)(120.f, ImGui::GetContentRegionAvail().y - bottom);
    // on the left what is installed
    ImGui::BeginChild("##all", ImVec2(half, tall), ImGuiChildFlags_Borders);
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##find", tr_lit("Buscar un objeto y tocarlo para sumarlo"), s.find, sizeof(s.find));
    asset_search::Query q;
    q.root = s.root / "Sceneryobjects";
    q.cwd = q.root;
    q.text = s.find;
    bool pending = false;
    const auto res = asset_search::query(q, pending);
    if (pending) ImGui::TextDisabled("%s", tr_lit("Buscando..."));
    if (res && s.find[0]) {
        ImGui::BeginChild("##hits");
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(res->hits.size()));
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& h = res->hits[static_cast<std::size_t>(i)];
                ImGui::PushID(i);
                const std::string rel = rg::object_path(s.root, h.path);
                const bool in = std::any_of(mine.begin(), mine.end(), [&](const auto& o) { return o.path == rel; });
                if (h.dir) {
                    if (ImGui::Selectable((h.name + "  [" + std::to_string(h.files) + "]").c_str())) {
                        std::vector<fs::path> v;
                        if (asset_search::files_under(h.path, false, 200, v))
                            for (const auto& f : v)
                                if (const std::string r = rg::object_path(s.root, f); !r.empty() && std::none_of(mine.begin(), mine.end(), [&](const auto& o) { return o.path == r; })) mine.push_back({r, -1});
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Una carpeta: suma todos sus objetos"));
                } else {
                    if (ImGui::Selectable((h.name + "   " + h.where).c_str(), in) && !in && !rel.empty()) mine.push_back({rel, -1});
                    thumb_tip(h.path);
                }
                ImGui::PopID();
            }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    // on the right the list's
    ImGui::BeginChild("##mine", ImVec2(0.f, tall), ImGuiChildFlags_Borders);
    if (mine.empty()) {
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextDisabled("%s", tr_lit("Sin objetos de este grupo: el mapa usa los de siempre."));
        ImGui::PopTextWrapPos();
    } else if (ImGui::SmallButton(tr_lit("Vaciar el grupo"))) {
        mine.clear();
    }
    if (std::none_of(mine.begin(), mine.end(), [&](const auto& o) { return o.path == s.look; })) s.look = mine.empty() ? std::string() : mine.front().path;
    const float list_tall = ImGui::GetContentRegionAvail().y * 0.5f;
    ImGui::BeginChild("##rows", ImVec2(0.f, s.look.empty() ? 0.f : list_tall));
    int gone = -1;
    const bool turns = houses || s.kind == static_cast<int>(rg::ObjectKind::lamp) || s.kind == static_cast<int>(rg::ObjectKind::shelter) || s.kind == static_cast<int>(rg::ObjectKind::stop_sign);
    for (std::size_t i = 0; i < mine.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::SmallButton("x")) gone = static_cast<int>(i);
        if (turns) {
            ImGui::SameLine();
            const char* const way[] = {"+X", "+Y", "-X", "-Y"};
            const int now = mine[i].face < 0 ? rg::usual_face(static_cast<rg::ObjectKind>(s.kind)) : mine[i].face;
            if (ImGui::SmallButton(way[now])) mine[i].face = (now + 1) % 4;
            hint(tr_lit("Qué lado del objeto mira a la calle. Si en el mapa sale de costado o de espaldas, tocalo para girarlo un cuarto de vuelta."));
        }
        ImGui::SameLine();
        const auto at = mine[i].path.find_last_of("\\/");
        if (ImGui::Selectable(mine[i].path.c_str() + (at == std::string::npos ? 0 : at + 1), s.look == mine[i].path)) s.look = mine[i].path;
        thumb_tip(s.root / fs::u8path(mine[i].path));
        ImGui::PopID();
    }
    if (gone >= 0) mine.erase(mine.begin() + gone);
    ImGui::EndChild();
    if (!s.look.empty()) { // (the one touched, to be turned round with the mouse)
        const ImVec2 room = ImGui::GetContentRegionAvail();
        draw_object_3d(s.root / fs::u8path(s.look), s.root, room.x, room.y);
    }
    ImGui::EndChild();

    ImGui::BeginDisabled(s.edit.empty());
    const bool save = ImGui::Button(tr_lit("Guardar y usar"));
    ImGui::EndDisabled();
    if (s.edit.empty()) hint(tr_lit("La lista está vacía: primero agregale algún objeto."));
    if (save) {
        s.edit.name = s.name;
        if (s.edit.name.find_first_not_of(" .") == std::string::npos) { // (left blank: one of our own that nobody has)
            const std::string base = s.from.empty() ? tr_lit("Lista") : s.from;
            for (int n = s.from.empty() ? 1 : 0; n < 1000; ++n) {
                s.edit.name = n ? base + " " + std::to_string(n) : base;
                if (std::find(s.names.begin(), s.names.end(), s.edit.name) == s.names.end()) break;
            }
        }
        if (rg::save_object_list(s.root, s.edit)) {
            if (!s.was.empty() && s.was != s.edit.name) (void)rg::delete_object_list(s.root, s.was);
            opt.objects = s.edit;
            s.read = false;
            changed = true;
            ImGui::CloseCurrentPopup();
        } else {
            opt.objects = s.edit; // (this map has it all the same)
            changed = true;
            s.said = tr_lit("No se pudo guardar la lista en el disco: este mapa la usa igual, pero no queda para otro.");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Cancelar"))) ImGui::CloseCurrentPopup();
    if (!s.was.empty()) {
        ImGui::SameLine();
        if (ImGui::Button(s.sure ? tr_lit("¿Seguro? Borrar") : tr_lit("Borrar la lista"))) {
            if (s.sure) {
                (void)rg::delete_object_list(s.root, s.was);
                if (opt.objects.name == s.was) opt.objects = {}, changed = true;
                s.read = false;
                ImGui::CloseCurrentPopup();
            }
            s.sure = !s.sure;
        }
    }
    ImGui::EndPopup();
    return changed;
}

} // namespace

bool draw_object_list(rg::Options& opt, const fs::path& omsi_root) {
    auto& s = st();
    if (s.root != omsi_root) s.root = omsi_root, s.read = false, s.maps.clear();
    if (!s.read) s.names = rg::object_lists(s.root), s.read = true;
    bool changed = false;
    ImGui::PushID("object_list");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr_lit("Objetos"));
    ImGui::SameLine();
    const float side = opt.objects.name.empty() ? 0.f : ImGui::CalcTextSize(tr_lit("Editar")).x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth((std::min)(ImGui::GetContentRegionAvail().x - side, ImGui::GetFontSize() * 16.f));
    bool make = false;
    if (ImGui::BeginCombo("##which", opt.objects.name.empty() ? tr_lit("Los de siempre") : opt.objects.name.c_str())) {
        if (ImGui::Selectable(tr_lit("Los de siempre"), opt.objects.name.empty())) opt.objects = {}, changed = true;
        for (const auto& n : s.names)
            if (ImGui::Selectable(n.c_str(), n == opt.objects.name)) opt.objects = rg::load_object_list(s.root, n), changed = true;
        ImGui::Separator();
        make = ImGui::Selectable(tr_lit("Lista nueva..."));
        ImGui::EndCombo();
    }
    hint(tr_lit("Con qué objetos se arma el mapa: faroles, árboles, casas, refugios, carteles, bancos y tachos. Podés hacer listas con los que tenés instalados y elegir una por mapa."));
    if (make) open_window({});
    if (!opt.objects.name.empty()) {
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Editar"))) open_window(opt.objects);
    }
    changed |= draw_window(opt);
    ImGui::PopID();
    return changed;
}

} // namespace omsi::ui
