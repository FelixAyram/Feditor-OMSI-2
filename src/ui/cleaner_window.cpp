// "Limpiar la carpeta de OMSI": the objects, splines and textures that no map uses (omsi/omsi_cleaner.hpp), with what each
// takes up. The user picks, confirms, and they go to a folder of Feditor's; from there back to their place, or to Windows'
// Recycle Bin, which is when the space can be had.
#include "omsi/logger.hpp"
#include "omsi/map_packager.hpp"
#include "omsi/map_restore_points.hpp"
#include "omsi/map_update.hpp"
#include "omsi/omsi_cleaner.hpp"
#include "omsi/path_utf8.hpp"
#include "ui/i18n.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>
#include <imgui_internal.h> // ImGuiItemFlags_MixedValue

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <future>
#include <string>
#include <utility>
#include <vector>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace cl = omsi::cleaner;
using i18n::tr_lit;

namespace {

struct Group { // a folder of Sceneryobjects or Splines
    std::size_t first = 0, end = 0;
    std::uintmax_t bytes = 0;
    bool from_game = false;
};
struct Looked {
    cl::Result r;
    bool steam = false; // what came with the game could be told
};
struct Cleaner {
    bool open = false, focus = false;
    fs::path root;
    cl::Progress at;
    std::future<Looked> look;
    std::future<cl::Moved> move;
    std::future<std::vector<cl::Batch>> count;
    std::future<std::pair<std::size_t, std::size_t>> back; // went back, did not
    std::future<bool> bin;
    Looked got;
    bool looked = false;
    std::vector<char> pick;
    std::vector<std::size_t> moving; // which of the list were sent
    std::vector<Group> groups;
    std::vector<cl::Batch> kept;
    std::uintmax_t picked_bytes = 0;
    std::size_t picked = 0;
    bool kinds[3]{true, true, true};
    int ask_bin = -1;
    std::string said;
    bool said_bad = false;
    ~Cleaner() { at.stop = true; }
};
Cleaner& cs() {
    static Cleaner c;
    return c;
}
std::string size_of(std::uintmax_t b) {
    char t[32];
    const double mb = static_cast<double>(b) / 1048576.0;
    if (mb >= 1024) std::snprintf(t, sizeof(t), "%.1f GB", mb / 1024);
    else if (mb >= 0.1) std::snprintf(t, sizeof(t), "%.1f MB", mb);
    else std::snprintf(t, sizeof(t), "%.0f KB", static_cast<double>(b) / 1024.0 + 0.5);
    return t;
}
template <class F> bool ready(const F& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
bool busy() {
    const auto& c = cs();
    return c.look.valid() || c.move.valid() || c.back.valid() || c.bin.valid();
}
void count_kept() {
    auto& c = cs();
    if (!c.count.valid()) c.count = std::async(std::launch::async, [root = c.root] { return cl::batches(root); });
}
void regroup() {
    auto& c = cs();
    c.groups.clear();
    const auto& v = c.got.r.items;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (c.groups.empty() || v[c.groups.back().first].package != v[i].package) c.groups.push_back({i, i, 0, false});
        auto& g = c.groups.back();
        g.end = i + 1, g.bytes += v[i].bytes, g.from_game |= v[i].from_game;
    }
}
bool shown(const cl::Item& i) { return cs().kinds[static_cast<int>(i.kind)]; }
void recount() {
    auto& c = cs();
    c.picked = 0, c.picked_bytes = 0;
    for (std::size_t i = 0; i < c.pick.size(); ++i)
        if (c.pick[i]) ++c.picked, c.picked_bytes += c.got.r.items[i].bytes;
}
void start_look() {
    auto& c = cs();
    if (busy()) return;
    c.got = {}, c.looked = false, c.pick.clear(), c.said.clear();
    regroup(), recount();
    c.at.stop = false, c.at.frac = 0.f, c.at.files = 0, c.at.stage = cl::Progress::Listing;
    c.look = std::async(std::launch::async, [&c, root = c.root] {
        Looked l;
        const auto steam = omsi::pack::load_steam_file_list(root);
        l.steam = !steam.files.empty();
        l.r = cl::scan(root, c.at, [&](const std::string& rel) { return steam.find(rel) != nullptr; });
        return l;
    });
}
// Windows asks by itself when something does not fit in the bin
bool to_recycle_bin(const fs::path& dir) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    auto from = fs::absolute(dir).make_preferred().wstring();
    from.push_back(L'\0'); // (a list, that ends with two)
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_NOERRORUI;
    const bool ok = SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
    if (com) CoUninitialize();
    return ok;
}
void say(std::string s, bool is_bad = false) { cs().said = std::move(s), cs().said_bad = is_bad; }

void take_results() {
    auto& c = cs();
    if (ready(c.look)) {
        c.got = c.look.get();
        c.looked = !c.got.r.cancelled;
        c.pick.assign(c.got.r.items.size(), 0);
        regroup(), recount();
        const auto& r = c.got.r;
        log::info("cleaner: " + std::to_string(r.items.size()) + " files of no map, " + size_of(r.bytes) + "; " + std::to_string(r.maps) + " maps, " +
                  std::to_string(r.tiles) + " tiles, unread " + std::to_string(r.unread.size()) + (r.map_unread ? " (a map's)" : ""));
        for (std::size_t i = 0; i < r.unread.size() && i < 50; ++i) log::warn("cleaner: could not read " + r.unread[i]);
    }
    if (ready(c.move)) {
        const auto m = c.move.get();
        for (const auto i : m.done) c.pick[c.moving[i]] = 2; // (gone from the list)
        std::vector<cl::Item> rest;
        for (std::size_t i = 0; i < c.pick.size(); ++i)
            if (c.pick[i] != 2) rest.push_back(std::move(c.got.r.items[i]));
        c.got.r.items = std::move(rest);
        c.got.r.bytes -= (std::min)(c.got.r.bytes, m.bytes);
        c.pick.assign(c.got.r.items.size(), 0);
        regroup(), recount(), count_kept();
        say(std::to_string(m.done.size()) + " " + tr_lit("archivos apartados") + " (" + size_of(m.bytes) + ")" +
                (m.failed.empty() ? std::string{} : ". " + std::to_string(m.failed.size()) + " " + tr_lit("no se pudieron mover: están en uso o cambiaron")),
            !m.failed.empty());
        log::info("cleaner: moved " + std::to_string(m.done.size()) + " to " + omsi::path_utf8(m.batch) + ", failed " + std::to_string(m.failed.size()));
    }
    if (ready(c.count)) c.kept = c.count.get();
    if (ready(c.back)) {
        const auto [n, no] = c.back.get();
        // what is back is not in the list: it has to be looked at again
        c.got = {}, c.looked = false, c.pick.clear();
        regroup(), recount(), count_kept();
        say(std::to_string(n) + " " + tr_lit("archivos de vuelta en su lugar") + (no ? ". " + std::to_string(no) + " " + tr_lit("no volvieron: ya hay otro archivo ahí") : std::string{}), no != 0);
    }
    if (ready(c.bin)) {
        const bool ok = c.bin.get();
        count_kept();
        say(ok ? tr_lit("En la Papelera de reciclaje: el espacio se libera al vaciarla.") : tr_lit("No se pudo mandar a la Papelera."), !ok);
    }
}

void draw_list() {
    auto& c = cs();
    auto& v = c.got.r.items;
    bool changed = false;
    const float w = ImGui::GetContentRegionAvail().x, x_size = (std::max)(w - ImGui::GetFontSize() * 7.f, 200.f);
    for (std::size_t k = 0; k < c.groups.size(); ++k) {
        const auto& g = c.groups[k];
        std::size_t seen = 0, on = 0;
        std::uintmax_t bytes = 0;
        for (std::size_t i = g.first; i < g.end; ++i)
            if (shown(v[i])) ++seen, on += c.pick[i] != 0, bytes += v[i].bytes;
        if (!seen) continue;
        ImGui::PushID(static_cast<int>(k));
        bool all = on == seen;
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, on && !all);
        if (ImGui::Checkbox("##all", &all)) {
            for (std::size_t i = g.first; i < g.end; ++i)
                if (shown(v[i])) c.pick[i] = all;
            changed = true;
        }
        ImGui::PopItemFlag();
        ImGui::SameLine();
        const bool open = ImGui::TreeNodeEx("##t", ImGuiTreeNodeFlags_SpanAvailWidth, "%s  (%d)%s%s", v[g.first].package.c_str(), static_cast<int>(seen), g.from_game ? "  ·  " : "",
                                            g.from_game ? tr_lit("de OMSI o un DLC") : "");
        ImGui::SameLine(x_size);
        ImGui::TextDisabled("%s", size_of(bytes).c_str());
        if (open) {
            std::vector<std::size_t> rows;
            rows.reserve(seen);
            for (std::size_t i = g.first; i < g.end; ++i)
                if (shown(v[i])) rows.push_back(i);
            ImGuiListClipper clip;
            clip.Begin(static_cast<int>(rows.size()));
            while (clip.Step())
                for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
                    const auto i = rows[static_cast<std::size_t>(r)];
                    ImGui::PushID(r);
                    bool is_on = c.pick[i] != 0;
                    const auto& show = v[i].show;
                    const std::string label = (show.size() > v[i].package.size() + 1 ? show.substr(v[i].package.size() + 1) : show) + "###f";
                    if (ImGui::Checkbox(label.c_str(), &is_on)) c.pick[i] = is_on, changed = true;
                    ImGui::SameLine(x_size);
                    ImGui::TextDisabled("%s", size_of(v[i].bytes).c_str());
                    ImGui::PopID();
                }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (changed) recount();
}

void draw_kept(bool locked) {
    auto& c = cs();
    if (c.kept.empty()) return;
    ImGui::SeparatorText(tr_lit("Apartados"));
    ImGui::TextDisabled("%s", tr_lit("Siguen ocupando lugar en el disco hasta que los mandes a la Papelera y la vacíes."));
    ImGui::BeginDisabled(locked);
    for (std::size_t i = 0; i < c.kept.size(); ++i) {
        const auto& b = c.kept[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s  ·  %d %s  ·  %s", b.when.c_str(), static_cast<int>(b.files), tr_lit("archivos"), size_of(b.bytes).c_str());
        ImGui::SameLine();
        if (c.ask_bin == static_cast<int>(i)) {
            if (ImGui::Button(tr_lit("Sí, a la Papelera"))) {
                c.ask_bin = -1;
                c.bin = std::async(std::launch::async, [d = b.dir] { return to_recycle_bin(d); });
            }
            ImGui::SameLine();
            if (ImGui::Button(tr_lit("Cancelar"))) c.ask_bin = -1;
        } else {
            if (ImGui::Button(tr_lit("Devolver a su lugar")))
                c.back = std::async(std::launch::async, [root = c.root, d = b.dir] {
                    std::vector<std::string> no;
                    const auto n = cl::put_back(root, d, &no);
                    return std::pair{n, no.size()};
                });
            ImGui::SameLine();
            if (ImGui::Button(tr_lit("Mandar a la Papelera"))) c.ask_bin = static_cast<int>(i);
        }
        ImGui::PopID();
        if (c.back.valid() || c.bin.valid()) break;
    }
    ImGui::EndDisabled();
}

} // namespace

bool cleaner_window_open() { return cs().open; }

void open_cleaner_window() {
    auto& c = cs();
    c.open = c.focus = true;
    const auto root = maps_folder().parent_path();
    if (root != c.root && !busy()) { // (another OMSI folder was chosen in the explorer)
        c.root = root;
        c.got = {}, c.looked = false, c.pick.clear(), c.kept.clear(), c.said.clear();
        regroup(), recount();
    }
    count_kept();
}

void draw_cleaner_window() {
    auto& c = cs();
    take_results();
    if (!c.open) return;
    const float em = ImGui::GetFontSize();
    const auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2((std::min)(em * 52.f, vp->Size.x * 0.95f), (std::min)(em * 42.f, vp->Size.y * 0.9f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (std::exchange(c.focus, false)) ImGui::SetNextWindowFocus();
    if (!ImGui::Begin((std::string(tr_lit("Limpiar la carpeta de OMSI")) + "###feditor_cleaner").c_str(), &c.open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("%s", tr_lit("Objetos (.sco), splines (.sli) y texturas que ningún mapa usa. Nada se toca sin que lo elijas y lo confirmes, y lo que saques se puede devolver."));
    ImGui::TextDisabled("%s", omsi::path_utf8(c.root).c_str());

    // with a map open, what was placed and not saved is only in the editor
    const bool map_open = !live_map_dir().empty(), making = omsi::routegen::global_job().running();
    const bool locked = busy() || map_open || making;
    if (map_open) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Hay un mapa abierto: podés mirar la lista, pero para sacar archivos abrí esto desde el menú de mapas, al iniciar Feditor."));
    else if (making) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Se está generando un mapa: esperá a que termine."));
    if (!c.said.empty()) ImGui::TextColored(theme::rgb(c.said_bad ? theme::warning : theme::success), "%s", c.said.c_str());
    ImGui::Separator();

    if (c.look.valid()) {
        const int stage = c.at.stage;
        const char* what = stage == cl::Progress::Listing ? tr_lit("Listando los archivos…") : stage == cl::Progress::Maps ? tr_lit("Leyendo todos los mapas…") : tr_lit("Siguiendo lo que usa cada objeto…");
        ImGui::TextUnformatted(what);
        ImGui::ProgressBar(stage == cl::Progress::Listing ? -1.f * static_cast<float>(ImGui::GetTime()) : c.at.frac.load(), ImVec2(-1.f, 0.f), std::to_string(c.at.files.load()).c_str());
        if (ImGui::Button(tr_lit("Cancelar"))) c.at.stop = true;
    } else if (c.move.valid()) {
        ImGui::TextUnformatted(tr_lit("Moviendo…"));
        ImGui::ProgressBar(c.at.frac, ImVec2(-1.f, 0.f));
        if (ImGui::Button(tr_lit("Cancelar"))) c.at.stop = true;
    } else {
        ImGui::BeginDisabled(busy() || making);
        if (ImGui::Button(c.looked ? tr_lit("Buscar de nuevo") : tr_lit("Buscar lo que no se usa"))) start_look();
        ImGui::EndDisabled();
        if (!c.looked) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", tr_lit("Lee todos los mapas: puede tardar unos minutos."));
        }
    }

    const auto& r = c.got.r;
    if (c.looked && !r.unread.empty()) {
        ImGui::TextColored(theme::rgb(theme::warning), "%d %s", static_cast<int>(r.unread.size()), tr_lit("archivos o carpetas no se pudieron leer: lo que hay junto a ellos cuenta como usado."));
        if (ImGui::IsItemHovered()) {
            std::string t;
            for (std::size_t i = 0; i < r.unread.size() && i < 30; ++i) t += r.unread[i] + "\n";
            ImGui::SetTooltip("%s", t.c_str());
        }
    }
    if (c.looked && r.map_unread) {
        ImGui::TextWrapped("%s", tr_lit("Uno de ellos es de un mapa, y no se puede saber qué usa: no se ofrece nada para sacar. Arreglá o quitá ese mapa y buscá de nuevo."));
        for (std::size_t i = 0; i < r.unread.size() && i < 12; ++i) ImGui::BulletText("%s", r.unread[i].c_str());
    } else if (c.looked && r.tiles == 0) {
        ImGui::TextWrapped("%s", tr_lit("No hay ningún mapa en esta carpeta: sin mapas no se puede saber qué sobra."));
    } else if (c.looked) {
        ImGui::Text("%d %s  ·  %d %s  ·  %s", r.maps, tr_lit("mapas leídos"), static_cast<int>(r.items.size()), tr_lit("archivos sin usar"), size_of(r.bytes).c_str());
        if (!c.got.steam) ImGui::TextDisabled("%s", tr_lit("No se encontraron los datos de Steam: no se puede marcar lo que es de OMSI o de un DLC."));
    }
    if (c.looked && !r.items.empty()) {
        ImGui::BeginDisabled(busy());
        const char* names[3] = {tr_lit("Objetos"), tr_lit("Splines"), tr_lit("Texturas")};
        for (int i = 0; i < 3; ++i) {
            if (i) ImGui::SameLine();
            if (ImGui::Checkbox(names[i], &c.kinds[i])) { // (nothing stays picked out of sight)
                for (std::size_t k = 0; k < c.pick.size(); ++k)
                    if (!shown(r.items[k])) c.pick[k] = 0;
                recount();
            }
        }
        ImGui::SameLine(0.f, em * 2.f);
        if (ImGui::Button(tr_lit("Elegir todo"))) {
            for (std::size_t k = 0; k < c.pick.size(); ++k) c.pick[k] = shown(r.items[k]) && !r.items[k].from_game;
            recount();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Menos lo que vino con OMSI o un DLC: eso se elige a mano."));
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Ninguno"))) {
            std::fill(c.pick.begin(), c.pick.end(), static_cast<char>(0));
            recount();
        }
        const float below = ImGui::GetFrameHeightWithSpacing() * (c.kept.empty() ? 1.6f : 4.2f + static_cast<float>((std::min)(c.kept.size(), std::size_t{3})));
        if (ImGui::BeginChild("##files", ImVec2(0.f, (std::max)(ImGui::GetContentRegionAvail().y - below, em * 8.f)), ImGuiChildFlags_Borders)) draw_list();
        ImGui::EndChild();
        ImGui::EndDisabled();

        ImGui::BeginDisabled(locked || c.picked == 0);
        if (ImGui::Button((std::string(tr_lit("Sacar lo elegido")) + "  (" + std::to_string(c.picked) + "  ·  " + size_of(c.picked_bytes) + ")###take").c_str())) ImGui::OpenPopup("###sure");
        ImGui::EndDisabled();
    }
    if (ImGui::BeginPopupModal((std::string(tr_lit("¿Sacar estos archivos?")) + "###sure").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(em * 34.f);
        ImGui::Text("%d %s  ·  %s", static_cast<int>(c.picked), tr_lit("archivos"), size_of(c.picked_bytes).c_str());
        ImGui::TextUnformatted(tr_lit("Se mueven a una carpeta de Feditor, dentro de la de OMSI. Desde esta ventana los podés devolver a su lugar o mandar a la Papelera."));
        ImGui::TextUnformatted(tr_lit("Los objetos que saques dejan de aparecer en el editor, y un mapa que bajes después puede necesitarlos. Cerrá OMSI antes de seguir."));
        ImGui::TextDisabled("%s", omsi::path_utf8(c.root / ".feditor" / "limpieza").c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button(tr_lit("Sí, sacarlos")) && !locked) {
            std::vector<cl::Item> go;
            c.moving.clear();
            for (std::size_t i = 0; i < c.pick.size(); ++i)
                if (c.pick[i]) go.push_back(r.items[i]), c.moving.push_back(i);
            c.said.clear();
            c.at.stop = false, c.at.frac = 0.f;
            c.move = std::async(std::launch::async, [&c, root = c.root, go = std::move(go)] {
                (void)omsi::map::feditor_data_dir(root); // (made hidden)
                return cl::set_aside(root, go, c.at);
            });
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cancelar")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    else if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) c.open = false;
    draw_kept(locked);
    ImGui::End();
}

} // namespace omsi::ui::map_hub
