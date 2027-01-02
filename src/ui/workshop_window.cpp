// "Workshop", in the top bar: buses to download, lines other people shared (made here again from their recipe), one's own
// profile. What goes over the net is workshop.hpp's; how a map turns into a text and back, map_share.hpp's.
#include "omsi/map_share.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/workshop.hpp"
#include "ui/i18n.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/map_editor_imgui_panel.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <future>
#include <string>
#include <utility>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace ws = omsi::workshop;
namespace rg = omsi::routegen;
using i18n::tr_lit;

namespace {

template <class T> bool ready(const std::future<T>& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

struct Shelf { // a list with what is being looked for
    ws::Query q;
    ws::Page page;
    std::future<ws::Page> job;
    bool again = true; // to be asked for
    char text[64]{};
};
struct Made { // a shared map on its way
    std::string err, title;
    rg::Options opt;
};
struct State {
    bool open = false, focus = false;
    Shelf buses, maps, own;
    ws::Profile me;
    std::future<ws::Profile> me_job;
    bool me_again = true;
    char name[40]{};
    std::string said;
    bool said_bad = false;
    // one thing at a time: a download, a map being prepared, stars, a name
    std::future<std::string> act;
    std::function<void()> then; // when it went well
    int act_item = 0;
    std::string act_done;
    std::future<Made> made;
    std::atomic<float> progress{0.f};
    std::atomic<std::uint64_t> bytes{0};
    std::atomic<bool> stop{false};
    // what would be shared
    bool sharing = false;
    std::future<rg::SharedMap> look;
    rg::SharedMap mine;
    char title[90]{}, about[620]{};
    int ask_delete = 0, ask_report = 0;
    ~State() { stop = true; } // (the futures wait for theirs)
};
State& ws_state() {
    static State s;
    return s;
}

void tell(std::string t, bool bad) { ws_state().said = std::move(t), ws_state().said_bad = bad; }
bool busy() { return ws_state().act.valid() || ws_state().made.valid(); }
void refresh() { auto& s = ws_state(); s.buses.again = s.maps.again = s.own.again = s.me_again = true; }
template <class F> void act(int item, std::string done, F&& f, std::function<void()> then = {}) {
    auto& s = ws_state();
    if (busy()) return;
    s.stop = false, s.progress = 0.f, s.bytes = 0;
    s.act_item = item, s.act_done = std::move(done), s.then = std::move(then);
    tell({}, false);
    s.act = std::async(std::launch::async, std::forward<F>(f));
}

std::string size_text(std::uint64_t b) {
    char t[40];
    if (b >= (1ull << 30)) std::snprintf(t, sizeof(t), "%.1f GB", static_cast<double>(b) / 1073741824.0);
    else std::snprintf(t, sizeof(t), "%.0f MB", (std::max)(1.0, static_cast<double>(b) / 1048576.0));
    return t;
}

// Five stars; give: they can be clicked, each half of one. Returns the half stars chosen, 0 none.
int stars(const char* id, double value, bool give) {
    const float r = ImGui::GetTextLineHeight() * 0.5f, step = r * 2.3f;
    const ImVec2 p = ImGui::GetCursorScreenPos(), size(step * 5.f, r * 2.f);
    bool click = false, over = false;
    if (give) click = ImGui::InvisibleButton(id, size), over = ImGui::IsItemHovered();
    else ImGui::Dummy(size);
    int half = static_cast<int>(std::lround(value * 2));
    if (over) half = (std::clamp)(static_cast<int>((ImGui::GetIO().MousePos.x - p.x) / (step * 0.5f)) + 1, 1, 10);
    auto* const dl = ImGui::GetWindowDrawList();
    const ImU32 on = ImGui::GetColorU32(theme::rgb(over ? theme::accent_hi : theme::accent)), off = ImGui::GetColorU32(theme::rgb(theme::line));
    const auto flags = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill; // (the triangles of a star would show where they meet)
    for (int k = 0; k < 5; ++k) {
        const ImVec2 c(p.x + step * static_cast<float>(k) + r, p.y + r);
        ImVec2 v[10];
        for (int a = 0; a < 10; ++a) {
            const float t = static_cast<float>(a) * 3.14159265f / 5.f, d = a % 2 ? r * 0.45f : r;
            v[a] = ImVec2(c.x + std::sin(t) * d, c.y - std::cos(t) * d);
        }
        const auto draw = [&](ImU32 col) {
            for (int a = 0; a < 10; ++a) dl->AddTriangleFilled(c, v[a], v[(a + 1) % 10], col);
        };
        draw(off);
        const int f = (std::clamp)(half - k * 2, 0, 2);
        if (!f) continue;
        dl->PushClipRect(ImVec2(c.x - r, c.y - r), ImVec2(f == 2 ? c.x + r : c.x, c.y + r), true);
        draw(on);
        dl->PopClipRect();
    }
    dl->Flags = flags;
    return click ? half : 0;
}

void muted(const std::string& t) {
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
    ImGui::TextUnformatted(t.c_str());
    ImGui::PopStyleColor();
}
bool main_button(const char* t, ImVec2 size = {}) {
    ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent_lo));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(theme::accent_hi));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::crust));
    const bool on = ImGui::Button(t, size);
    ImGui::PopStyleColor(3);
    return on;
}

void make_map(const ws::Item& i) {
    auto& s = ws_state();
    if (busy()) return;
    s.stop = false, s.bytes = 0, s.act_item = i.id;
    tell({}, false);
    s.made = std::async(std::launch::async, [i, root = omsi_root_for_merge()] {
        auto& st = ws_state();
        Made m;
        m.title = i.title;
        if (const auto text = ws::recipe(i, m.err); m.err.empty() && !rg::options_from_shared(text, root, m.opt, m.err, st.bytes, st.stop) && m.err.empty()) m.err = tr_lit("Cancelado");
        return m;
    });
}

void draw_item(const ws::Item& i, bool own) {
    auto& s = ws_state();
    ImGui::PushID(i.id);
    ImGui::BeginChild("##item", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    const float side = 190.f, w = ImGui::GetContentRegionAvail().x;
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(w - side);
    if (ImFont* const f = ui_font_title()) ImGui::PushFont(f);
    ImGui::TextUnformatted(i.title.c_str());
    if (ui_font_title()) ImGui::PopFont();
    std::string where = i.line;
    if (!i.place.empty()) where += (where.empty() ? "" : "  ·  ") + i.place;
    if (i.bus && !i.version.empty()) where = std::string(tr_lit("Versión ")) + i.version;
    if (!where.empty()) muted(where);
    char b[200];
    std::string facts;
    if (!i.bus) {
        std::snprintf(b, sizeof(b), tr_lit("%.1f km  ·  %d tiles  ·  %d paradas  ·  "), i.km, i.tiles, i.stops);
        facts = b;
    }
    facts += size_text(i.bytes);
    ImGui::TextUnformatted(facts.c_str());
    if (!i.bus && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Lo que ocupó en la PC de quien lo compartió. Del Workshop se bajan unos KB: el mapa se hace en tu PC."));
    if (!i.about.empty()) ImGui::TextUnformatted(i.about.c_str());
    if (!i.bus) muted(std::string(tr_lit("De ")) + (i.author.empty() ? tr_lit("anónimo") : i.author));
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    ImGui::SameLine(w - side + 12.f);
    ImGui::BeginGroup();
    (void)stars("##rating", i.rating, false);
    if (i.votes) std::snprintf(b, sizeof(b), tr_lit("%.1f de 5 (votos: %d)"), i.rating, i.votes);
    muted(i.votes ? b : tr_lit("Sin votos todavía"));
    std::snprintf(b, sizeof(b), tr_lit("Descargas: %d"), i.downloads);
    muted(b);
    const bool this_one = busy() && s.act_item == i.id;
    if (this_one && (s.made.valid() || s.progress > 0.f)) {
        if (s.made.valid()) std::snprintf(b, sizeof(b), "%.0f MB", static_cast<double>(s.bytes) / 1048576.0);
        ImGui::ProgressBar(s.made.valid() ? -static_cast<float>(ImGui::GetTime()) : s.progress.load(), ImVec2(side - 24.f, 0.f), s.made.valid() && s.bytes ? b : s.made.valid() ? "" : nullptr);
        if (ImGui::SmallButton(tr_lit("Cancelar"))) s.stop = true;
    } else if (!own) {
        ImGui::BeginDisabled(busy() || (!i.bus && rg::global_job().running()));
        if (main_button(i.bus ? i.got ? tr_lit("Instalar de nuevo") : tr_lit("Descargar e instalar") : tr_lit("Generar este mapa"), ImVec2(side - 24.f, 0.f))) {
            if (!i.bus) make_map(i);
            else
                act(i.id, tr_lit("Listo: el bus ya está en OMSI 2. En Feditor lo encontrás en Buses."), [i, root = omsi_root_for_merge()] {
                    auto& st = ws_state();
                    auto e = ws::install_bus(i, root, st.progress, st.stop);
                    if (e.empty()) (void)ws::mark_got(i.id);
                    return e;
                }, refresh);
        }
        ImGui::EndDisabled();
    }
    if (!own && i.got && (!i.user || i.user != s.me.id)) {
        muted(tr_lit("Tu puntaje:"));
        ImGui::BeginDisabled(busy());
        if (const int h = stars("##give", i.mine / 2.0, true)) act(i.id, tr_lit("Gracias por puntuar."), [id = i.id, h] { return ws::rate(id, h); }, refresh);
        ImGui::EndDisabled();
    }
    ImGui::BeginDisabled(busy());
    if (own && ImGui::SmallButton(s.ask_delete == i.id ? tr_lit("Confirmar: sacarlo") : tr_lit("Sacar del Workshop"))) {
        if (std::exchange(s.ask_delete, i.id) == i.id) s.ask_delete = 0, act(i.id, tr_lit("Ya no está en el Workshop."), [id = i.id] { return ws::remove(id); }, refresh);
    }
    if (!own && !i.bus && i.user != s.me.id && ImGui::SmallButton(s.ask_report == i.id ? tr_lit("Confirmar: denunciar") : tr_lit("Denunciar"))) {
        if (std::exchange(s.ask_report, i.id) == i.id) s.ask_report = 0, act(i.id, tr_lit("Gracias: lo vamos a mirar."), [id = i.id] { return ws::report(id, "-"); });
    }
    ImGui::EndDisabled();
    ImGui::EndGroup();
    ImGui::EndChild();
    ImGui::PopID();
}

void draw_shelf(Shelf& l, bool own) {
    if (!own) {
        ImGui::SetNextItemWidth(260.f);
        if (ImGui::InputTextWithHint("##find", l.q.buses ? tr_lit("Buscar un bus") : tr_lit("Línea, ciudad o usuario"), l.text, sizeof(l.text), ImGuiInputTextFlags_EnterReturnsTrue)) l.q.page = 0, l.again = true;
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Buscar"))) l.q.page = 0, l.again = true;
        ImGui::SameLine();
        const char* const by[] = {tr_lit("Más descargados"), tr_lit("Mejor puntuados"), tr_lit("Más nuevos")};
        ImGui::SetNextItemWidth(170.f);
        if (ImGui::Combo("##sort", &l.q.sort, by, 3)) l.q.page = 0, l.again = true;
    }
    if (ready(l.job)) l.page = l.job.get();
    if (l.again && !l.job.valid()) {
        l.again = false;
        l.q.text = l.text;
        l.job = std::async(std::launch::async, [q = l.q] { return ws::list(q); });
    }
    if (ImGui::BeginChild("##list", ImVec2(0.f, -ImGui::GetFrameHeightWithSpacing()))) {
        if (!l.page.error.empty()) ImGui::TextWrapped("%s", l.page.error.c_str());
        else if (l.page.items.empty()) muted(l.job.valid() ? tr_lit("Buscando…") : own ? tr_lit("Todavía no compartiste ningún mapa.") : tr_lit("No hay nada todavía."));
        for (const auto& i : l.page.items) draw_item(i, own);
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(l.q.page == 0 || l.job.valid());
    if (ImGui::Button("<##prev")) --l.q.page, l.again = true;
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::Text("%d", l.q.page + 1);
    ImGui::SameLine();
    ImGui::BeginDisabled(!l.page.more || l.job.valid());
    if (ImGui::Button(">##next")) ++l.q.page, l.again = true;
    ImGui::EndDisabled();
}

void draw_share() {
    auto& s = ws_state();
    if (ready(s.look)) {
        s.mine = s.look.get();
        const auto t = s.mine.line.empty() ? s.mine.place : std::string(tr_lit("Línea ")) + s.mine.line + (s.mine.place.empty() ? "" : " - " + s.mine.place);
        std::snprintf(s.title, sizeof(s.title), "%s", t.c_str());
    }
    if (s.look.valid()) return muted(tr_lit("Mirando el mapa…"));
    if (ImGui::SmallButton(tr_lit("< Volver"))) return void(s.sharing = false);
    if (!s.mine.why.empty()) return ImGui::TextWrapped("%s", s.mine.why.c_str());
    char b[200];
    std::snprintf(b, sizeof(b), tr_lit("%.1f km  ·  %d tiles  ·  %d paradas  ·  "), s.mine.km, s.mine.tiles, s.mine.stops);
    ImGui::TextUnformatted((b + size_text(s.mine.bytes)).c_str());
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##title", tr_lit("Título"), s.title, sizeof(s.title));
    muted(tr_lit("Descripción (opcional)"));
    ImGui::InputTextMultiline("##about", s.about, sizeof(s.about), ImVec2(-1.f, 90.f));
    ImGui::TextWrapped("%s", tr_lit("Se publica la receta del mapa: la línea, las opciones y lo que cambiaste en la vista previa. Con ella, Feditor hace el mismo recorrido en la PC de quien lo baje."));
    ImGui::TextWrapped("%s", tr_lit("No van los objetos ni las calles que agregaste a mano, ni ningún archivo tuyo."));
    std::snprintf(b, sizeof(b), tr_lit("Lo va a ver cualquiera, como de: %s"), s.me.name.empty() ? tr_lit("anónimo") : s.me.name.c_str());
    ImGui::TextUnformatted(b);
    ImGui::BeginDisabled(busy() || !s.title[0]);
    if (main_button(tr_lit("Publicar en el Workshop")))
        act(0, tr_lit("Publicado. Gracias por compartirlo."), [m = s.mine, t = std::string(s.title), a = std::string(s.about)] { return ws::publish(m, t, a); }, [] {
            ws_state().sharing = false;
            ws_state().about[0] = 0;
            refresh();
        });
    ImGui::EndDisabled();
}

void draw_profile() {
    auto& s = ws_state();
    ImGui::TextWrapped("%s", tr_lit("El nombre es opcional: sin él, lo que compartas sale como anónimo. No hace falta correo ni contraseña."));
    ImGui::SetNextItemWidth(260.f);
    ImGui::InputTextWithHint("##name", tr_lit("Nombre de usuario"), s.name, sizeof(s.name));
    ImGui::SameLine();
    ImGui::BeginDisabled(busy());
    if (ImGui::Button(tr_lit("Guardar"))) act(0, tr_lit("Nombre guardado."), [n = std::string(s.name)] { return ws::set_name(n); }, refresh);
    ImGui::EndDisabled();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
    ImGui::TextWrapped("%s", tr_lit("El perfil vive en esta PC, en workshop_key.txt. Guardá una copia: sin ese archivo no se recupera, y quien lo tenga puede usar tu perfil."));
    ImGui::PopStyleColor();
    if (s.me.id) {
        char b[200];
        std::snprintf(b, sizeof(b), tr_lit("Mapas compartidos: %d  ·  Descargas: %d  ·  %.1f de 5 (votos: %d)"), s.me.items, s.me.downloads, s.me.rating, s.me.votes);
        ImGui::TextUnformatted(b);
        ImGui::Separator();
        if (std::exchange(s.own.q.user, s.me.id) != s.me.id) s.own.again = true;
        draw_shelf(s.own, true);
    }
}

} // namespace

bool workshop_open() { return ws_state().open; }
void open_workshop_window(bool on) {
    auto& s = ws_state();
    s.open = s.focus = on;
    if (on) refresh();
}

void draw_workshop_window() {
    auto& s = ws_state();
    if (ready(s.act)) {
        const auto e = s.act.get();
        tell(e.empty() ? s.act_done : e, !e.empty());
        if (e.empty() && s.then) s.then();
    }
    if (ready(s.made)) {
        auto m = s.made.get();
        if (!m.err.empty()) tell(m.err, true);
        else if (!start_shared_map(std::move(m.opt), m.title)) tell(tr_lit("Ya se está generando otro mapa: esperá a que termine."), true);
        else act(s.act_item, tr_lit("Generando el mapa: el avance está abajo."), [id = s.act_item] { return (void)ws::mark_got(id), std::string(); }, refresh);
    }
    if (ready(s.me_job)) {
        s.me = s.me_job.get();
        if (!s.name[0]) std::snprintf(s.name, sizeof(s.name), "%s", s.me.name.c_str());
    }
    if (!s.open) return;
    const bool there = !ws::server().empty();
    if (there && s.me_again && !s.me_job.valid()) {
        s.me_again = false;
        s.me_job = std::async(std::launch::async, [] { return ws::profile(0); });
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2((std::min)(820.f, vp->Size.x - 20.f), (std::min)(680.f, vp->Size.y - 40.f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(620.f, 420.f), ImVec2(FLT_MAX, FLT_MAX));
    if (std::exchange(s.focus, false)) ImGui::SetNextWindowFocus();
    if (ImGui::Begin("Workshop###feditor_workshop", &s.open, ImGuiWindowFlags_NoCollapse)) {
        if (!there) {
            ImGui::TextWrapped("%s", tr_lit("El Workshop todavía no está abierto: llega con una próxima versión."));
        } else {
            if (!s.said.empty()) ImGui::TextColored(theme::rgb(s.said_bad ? theme::danger : theme::success), "%s", s.said.c_str());
            if (ImGui::BeginTabBar("##tabs")) {
                if (ImGui::BeginTabItem((std::string(tr_lit("Buses")) + "###buses").c_str())) {
                    s.buses.q.buses = true;
                    draw_shelf(s.buses, false);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem((std::string(tr_lit("Mapas")) + "###maps").c_str())) {
                    if (s.sharing) {
                        draw_share();
                    } else {
                        if (main_button(tr_lit("Compartir el mapa abierto"))) {
                            s.sharing = true;
                            s.look = std::async(std::launch::async, [d = live_map_dir()] { return rg::share_map(d); });
                        }
                        draw_shelf(s.maps, false);
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem((std::string(tr_lit("Mi perfil")) + "###me").c_str())) {
                    draw_profile();
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
    }
    ImGui::End();
}

} // namespace omsi::ui::map_hub
