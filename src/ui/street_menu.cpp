#include "ui/street_menu.hpp"

#include "ui/i18n.hpp"
#include "ui/theme.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cstring>

namespace omsi::ui::street_menu {
namespace {

using i18n::tr_lit;
using D = demo::Id;

ImU32 col(std::uint32_t c, float a = 1.f) { return ImGui::GetColorU32(theme::rgb(c, a)); }

struct Subject {
    Page page;
    D pic;
    const char *name, *text;
};
// (the order in which a street is made: drawn, joined, then what goes on it)
const Subject kSubjects[] = {
    {Page::Draw, D::DrawCurve, "Dibujar una calle", "Recta, con curva, o varias manzanas juntas"},
    {Page::Cross, D::CrossClick, "Unir calles en un cruce", "Cruces, rotondas y bifurcaciones"},
    {Page::Lanes, D::TwoWay, "Cambiar los carriles", "Sumar, sacar o cambiar la mano"},
    {Page::Add, D::Bay, "Agregar algo a la calle", "Paradas, sendas, lomos, garajes"},
    {Page::Shape, D::Straighten, "Arreglar la forma", "Enderezar, emparejar, cortar o unir"},
    {Page::Kind, D::CopyKind, "Cambiar el tipo de calle", "Que quede igual a otra calle"},
    {Page::Bridge, D::Deck, "Hacer un puente o un túnel", "Subirla o bajarla, con sus rampas"},
    {Page::Bus, D::Metrobus, "Poner Metrobús", "Carriles y estaciones para colectivos"},
};

void small_text(const char* s, std::uint32_t c = theme::muted, float k = 0.9f) {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * k);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(c));
    ImGui::TextWrapped("%s", s);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
void big_text(const char* s) {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
    ImGui::TextWrapped("%s", s);
    ImGui::PopFont();
}
// a picture that moves only with the mouse on what it belongs to: a panel of moving pictures tires
void picture(ImDrawList* dl, const ImVec2& a, const ImVec2& b, D id, bool moving, bool tiny, ImU32 back) {
    const float t = moving ? static_cast<float>(ImGui::GetTime()) : 3.f;
    demo::scene(dl, a, b, id, t, tiny && !moving, ImGui::GetStyle().Alpha, back);
}

bool subject_row(const Subject& s) {
    const float h = 60.f, pw = 76.f, w = ImGui::GetContentRegionAvail().x;
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
    const char *name = tr_lit(s.name), *text = tr_lit(s.text);
    const bool hit = ImGui::InvisibleButton(s.name, ImVec2(w, h)), hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    auto* dl = ImGui::GetWindowDrawList();
    const ImU32 back = col(hov ? theme::surface_hi : theme::surface);
    dl->AddRectFilled(a, b, back, 12.f);
    picture(dl, ImVec2(a.x + 8.f, a.y + 8.f), ImVec2(a.x + 8.f + pw, b.y - 8.f), s.pic, hov, true, back);
    const float x = a.x + pw + 22.f;
    dl->PushClipRect(a, ImVec2(b.x - 24.f, b.y), true);
    auto* font = ImGui::GetFont();
    const float one = ImGui::GetFontSize(), two = one * 0.86f, y = a.y + (h - one - two - 5.f) * 0.5f;
    dl->AddText(font, one, ImVec2(x, y), col(theme::text), name);
    dl->AddText(font, two, ImVec2(x, y + one + 5.f), col(theme::muted), text);
    dl->PopClipRect();
    const float cx = b.x - 14.f, cy = 0.5f * (a.y + b.y);
    const ImVec2 arrow[3] = {{cx - 3.f, cy - 5.f}, {cx + 2.f, cy}, {cx - 3.f, cy + 5.f}};
    dl->AddPolyline(arrow, 3, col(hov ? theme::accent : theme::disabled), 0, 2.f);
    return hit;
}

// a tile: the picture over its name (two lines if it needs them)
bool tile(const Item& it, float w, bool off) {
    const float ph = w * 0.5f, pad = 6.f, line = ImGui::GetTextLineHeight(), h = ph + pad + line * 2.f + 10.f;
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
    ImGui::BeginDisabled(off);
    const bool hit = ImGui::InvisibleButton(it.name, ImVec2(w, h));
    demo::hover(it.pic, it.name, it.text);
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    auto* dl = ImGui::GetWindowDrawList();
    const ImU32 back = col(hov || it.on ? theme::surface_hi : theme::surface);
    dl->AddRectFilled(a, b, back, 12.f);
    picture(dl, ImVec2(a.x + pad, a.y + pad), ImVec2(b.x - pad, a.y + ph), it.pic, hov, true, back);
    if (it.on) dl->AddRect(a, b, col(theme::accent), 12.f, 0, 2.f);
    const float room = w - 12.f;
    const char* end = ImGui::FindRenderedTextEnd(it.name);
    const ImVec2 z = ImGui::CalcTextSize(it.name, end, false, room);
    const ImVec2 at(a.x + 6.f + (std::max)(0.f, (room - z.x) * 0.5f), a.y + ph + 5.f + (std::max)(0.f, (line * 2.f - z.y) * 0.5f));
    dl->PushClipRect(a, b, true);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, col(theme::text), it.name, end, room);
    dl->PopClipRect();
    ImGui::EndDisabled();
    return hit;
}

// the tool that waits: what to do now, in one sentence, with its measures and the way out
void waiting(const Info& info, const Item& it) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::rgb(theme::accent, 0.13f));
    ImGui::PushStyleColor(ImGuiCol_Border, theme::rgb(theme::accent, 0.7f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f, 12.f));
    if (ImGui::BeginChild("##waiting", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::accent_hi));
        big_text(tr_lit("Ahora hacé clic en el mapa"));
        ImGui::PopStyleColor();
        ImGui::TextUnformatted(it.name, ImGui::FindRenderedTextEnd(it.name));
        if (it.text) small_text(it.text);
        if (it.more) {
            ImGui::Spacing();
            it.more();
        }
        ImGui::Spacing();
        if (ImGui::Button(tr_lit("Listo, terminé"), ImVec2(-FLT_MIN, 34.f)) && info.done) info.done();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

// (as it is written, or without the capitals and accents: "darsena" finds "Dársena")
std::string plain(const char* s) {
    std::string r;
    for (const char* end = ImGui::FindRenderedTextEnd(s); s < end;) {
        unsigned c = 0;
        s += ImTextCharFromUtf8(&c, s, end);
        static const struct { unsigned from; char to; } same[] = {{0xE1, 'a'}, {0xC1, 'a'}, {0xE9, 'e'}, {0xC9, 'e'}, {0xED, 'i'}, {0xCD, 'i'}, {0xF3, 'o'}, {0xD3, 'o'},
                                                                 {0xFA, 'u'}, {0xDA, 'u'}, {0xFC, 'u'}, {0xE4, 'a'}, {0xF6, 'o'}, {0xE3, 'a'}, {0xF5, 'o'}, {0xE7, 'c'}, {0xE8, 'e'}, {0xEA, 'e'}, {0xF1, 'n'}};
        for (const auto& q : same)
            if (q.from == c) c = static_cast<unsigned char>(q.to);
        if (c < 128) r += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        else {
            char u[5]{};
            ImTextCharToUtf8(u, c);
            r += u;
        }
    }
    return r;
}

} // namespace

void draw(State& s, const Info& info, const std::vector<Item>& items) {
    const Item* wait = nullptr;
    for (const auto& it : items)
        if (it.on) wait = &it;
    if (wait && !s.waited) ImGui::SetNextItemOpen(true); // (what it waits for has to be seen)
    s.waited = wait != nullptr;
    s.open = demo::header(demo::Id::TwoWay, tr_lit("Herramientas de calle"));
    if (!s.open) return;
    ImGui::PushID("street_menu");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.f, 8.f));
    const bool none = info.picked == 0;

    if (s.page == Page::Home) {
        big_text(none ? tr_lit("¿Qué querés hacer?") : tr_lit("¿Qué le hacemos a esta calle?"));
        if (none) small_text(tr_lit("Tocá una calle en el mapa para cambiarla, o empezá una nueva."));
        else small_text((info.name + " · " + info.about).c_str());
    } else {
        const Subject* now = nullptr;
        for (const auto& q : kSubjects)
            if (q.page == s.page) now = &q;
        if (ImGui::ArrowButton("##back", ImGuiDir_Left)) s.page = Page::Home;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Volver"));
        ImGui::SameLine();
        ImGui::BeginGroup();
        big_text(now ? tr_lit(now->name) : "");
        ImGui::EndGroup();
        if (!none) small_text((info.name + " · " + info.about).c_str());
    }
    ImGui::Spacing();
    if (wait) {
        waiting(info, *wait);
        ImGui::Spacing();
    }

    const auto tiles = [&](const std::vector<const Item*>& list) {
        const float gap = ImGui::GetStyle().ItemSpacing.x, w = (ImGui::GetContentRegionAvail().x - gap) * 0.5f - 0.5f;
        int n = 0;
        const char* group = nullptr;
        for (const auto* it : list) {
            if (it->group && (!group || std::strcmp(group, it->group) != 0)) {
                group = it->group, n = 0;
                ImGui::Spacing();
                small_text(group, theme::accent_hi, 1.f);
            }
            if (n++ % 2) ImGui::SameLine();
            if (tile(*it, w, it->off || (it->street && none)) && it->run) it->run();
        }
    };

    if (s.page == Page::Home) {
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.f, 8.f));
        ImGui::InputTextWithHint("##find", tr_lit("Buscar: parada, lomo, puente..."), s.find, sizeof s.find);
        ImGui::PopStyleVar();
        if (s.find[0]) {
            std::vector<const Item*> got;
            const auto want = plain(s.find);
            for (const auto& it : items)
                if (plain(it.name).find(want) != std::string::npos || (it.text && plain(it.text).find(want) != std::string::npos)) {
                    got.push_back(&it);
                    if (got.size() == 12) break;
                }
            if (got.empty()) small_text(tr_lit("No encontré nada con ese nombre."));
            std::vector<Item> flat; // (without their groups' titles)
            for (const auto* it : got) flat.push_back(*it), flat.back().group = nullptr;
            got.clear();
            for (const auto& it : flat) got.push_back(&it);
            tiles(got);
        } else {
            for (const auto& q : kSubjects)
                if (subject_row(q)) s.page = q.page;
        }
    } else {
        bool street = false;
        std::vector<const Item*> list;
        for (const auto& it : items)
            if (it.page == s.page) list.push_back(&it), street |= it.street;
        if (street && none) {
            small_text(tr_lit("Primero tocá una calle en el mapa."), theme::warning, 1.f);
        } else if (street && info.scope && s.page != Page::Cross && s.page != Page::Add && s.page != Page::Draw) {
            small_text(tr_lit("¿Hasta dónde?"), theme::accent_hi, 1.f);
            info.scope();
        }
        tiles(list);
    }
    ImGui::Spacing();
    if (info.all && ImGui::Button(tr_lit("Medidas y más opciones"), ImVec2(-FLT_MIN, 0.f))) info.all();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

} // namespace omsi::ui::street_menu
