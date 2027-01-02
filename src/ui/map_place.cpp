// Where a new map is kept (the OMSI folder, or another disk with a link in maps), and the window that moves one that is
// already there. What is done is in omsi/map_elsewhere.hpp; the disks are asked on a worker: one may be a network folder.
#include "omsi/editor_map_workspace.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_elsewhere.hpp"
#include "omsi/map_update.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/route_map_gen.hpp"
#include "ui/i18n.hpp"
#include "ui/launcher.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <future>
#include <optional>
#include <string>
#include <utility>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace el = omsi::map::elsewhere;
using i18n::tr_lit;

namespace {

std::string size_of(std::uintmax_t b) {
    char t[32];
    const double mb = static_cast<double>(b) / 1048576.0;
    if (mb >= 1024) std::snprintf(t, sizeof(t), "%.1f GB", mb / 1024);
    else std::snprintf(t, sizeof(t), "%.0f MB", mb);
    return t;
}
template <class T> bool ready(const std::future<T>& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
void says(const std::string& t, std::uint32_t color) {
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(color));
    ImGui::TextWrapped("%s", t.c_str());
    ImGui::PopStyleColor();
}
std::optional<fs::path> ask_folder() {
    return launcher::browse_omsi_root(static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw), i18n::tr_litw(L"Elegí dónde guardar los mapas"));
}

// ---- where new ones go ----
struct Disks {
    fs::path root, home;
    std::string problem, hint;
    std::optional<std::uintmax_t> in_omsi, in_home;
    std::uintmax_t empty = 0, usual = 0; // what a map takes: an empty one, and those made here of a line (0: there is none)
};
struct Place {
    std::future<Disks> look;
    std::optional<Disks> is;
    double looked = -100.0;
    bool again = false;
    std::string failed;
};
Place& pl() {
    static Place p;
    return p;
}
Disks look_at(const fs::path& root, std::uintmax_t usual) {
    Disks d;
    d.root = root, d.home = el::home(root);
    d.in_omsi = el::room(root / "maps");
    if (!d.home.empty()) {
        d.problem = el::problem(root, d.home);
        if (d.problem.empty()) d.hint = el::hint(root, d.home), d.in_home = el::room(d.home);
    }
    d.empty = el::bytes_of(map::omsi_new_map_template(root));
    d.usual = usual;
    if (!usual) { // (of a few of them: reading every folder takes long)
        std::error_code ec;
        int n = 0;
        for (fs::directory_iterator it(root / "maps", ec), end; !ec && it != end && n < 4; it.increment(ec)) {
            std::error_code e;
            if (fs::exists(it->path() / "feditor_recorrido.txt", e)) d.usual += el::bytes_of(it->path()), ++n;
        }
        if (n) d.usual /= static_cast<std::uintmax_t>(n);
    }
    return d;
}
void look() {
    auto& p = pl();
    const auto root = omsi_root_for_merge();
    if (ready(p.look)) p.is = p.look.get(), p.looked = ImGui::GetTime();
    const bool other = !p.is || p.is->root != root;
    if (p.look.valid() || root.empty() || !(other || p.again || ImGui::GetTime() - p.looked > 15.0)) return;
    p.again = false;
    p.look = std::async(std::launch::async, look_at, root, other ? 0 : p.is->usual);
}
void choose(const fs::path& dir) {
    auto& p = pl();
    p.failed = el::set_home(omsi_root_for_merge(), dir) ? "" : tr_lit("No se pudo escribir en la carpeta de OMSI.");
    if (p.failed.empty() && p.is) p.is->home = dir, p.is->problem.clear(), p.is->hint.clear(), p.is->in_home.reset();
    p.again = true;
}

// ---- moving one ----
struct Move {
    bool open = false, back = false, over = false;
    fs::path root, live, to, real;
    std::string why, no;
    el::Progress at;
    std::future<std::string> job;
    std::future<std::pair<std::uintmax_t, std::optional<std::uintmax_t>>> sizes; // the map's, and the room where it goes
    std::optional<std::pair<std::uintmax_t, std::optional<std::uintmax_t>>> size;
    ~Move() { at.stop = true; }
};
Move& mv() {
    static Move m;
    return m;
}
void measure() {
    auto& m = mv();
    m.size.reset();
    m.why.clear();
    if (!m.back && m.to.empty()) return;
    m.sizes = std::async(std::launch::async, [live = m.live, to = m.back ? m.root : m.to] { return std::pair{el::bytes_of(live), el::room(to)}; });
}

} // namespace

void draw_map_place(bool of_a_line) {
    look();
    auto& p = pl();
    ImGui::SeparatorText(tr_lit("Dónde se guarda"));
    if (!p.is) {
        ImGui::TextDisabled("%s", tr_lit("Mirando el espacio de los discos…"));
        return;
    }
    const Disks d = *p.is; // (choose() changes it)
    const auto free = [](const std::optional<std::uintmax_t>& b) { return b ? " (" + std::string(tr_lit("libre:")) + " " + size_of(*b) + ")" : std::string(); };
    ImGui::PushID("place");
    if (ImGui::RadioButton((std::string(tr_lit("En la carpeta de OMSI")) + free(d.in_omsi) + "###omsi").c_str(), d.home.empty()) && !d.home.empty()) choose({});
    bool ask = ImGui::RadioButton((std::string(tr_lit("En otro disco o carpeta")) + free(d.in_home) + "###other").c_str(), !d.home.empty()) && d.home.empty();
    if (!d.home.empty()) {
        ImGui::SameLine();
        ask = ImGui::SmallButton(tr_lit("Cambiar…")) || ask;
        says(path_utf8(d.home), theme::muted);
    }
    if (ask)
        if (const auto dir = ask_folder()) choose(*dir);
    ImGui::PopID();
    if (!p.failed.empty()) says(p.failed, theme::danger);
    if (!d.problem.empty()) return says(d.problem, theme::danger);
    if (!d.hint.empty()) says(d.hint, theme::warning);
    const auto room = d.home.empty() ? d.in_omsi : d.in_home;
    const std::uintmax_t takes = of_a_line ? d.usual : d.empty;
    if (room && *room < (of_a_line ? (std::max)(takes * 2, std::uintmax_t{2} << 30) : takes + (std::uintmax_t{200} << 20))) {
        std::string t = std::string(tr_lit("Queda poco espacio en ese disco:")) + " " + size_of(*room) + ".";
        if (takes) t += " " + std::string(of_a_line ? tr_lit("Tus mapas hechos de una línea ocupan en promedio:") : tr_lit("Un mapa vacío ocupa:")) + " " + size_of(takes) + ".";
        if (d.home.empty()) t += " " + std::string(tr_lit("Podés elegir otro disco."));
        says(t, theme::warning);
    }
    if (!d.home.empty()) says(tr_lit("OMSI lo ve igual, por un enlace en maps. Vale para todos los mapas nuevos. Las calles y casas propias de un mapa (Splines y Sceneryobjects) siguen en la carpeta de OMSI."), theme::muted);
}
bool map_place_ok() { return !pl().is || pl().is->problem.empty(); }

void open_map_move(const fs::path& live, bool back) {
    auto& m = mv();
    if (m.job.valid()) return void(m.open = true);
    m.open = true, m.back = back, m.over = false;
    m.live = live, m.root = live.parent_path().parent_path();
    m.real = el::target_of(live).value_or(fs::path());
    m.to = back ? fs::path() : el::home(m.root);
    m.no.clear();
    measure();
}
bool map_move_open() { return mv().open; }

void draw_map_move() {
    auto& m = mv();
    if (ready(m.sizes)) m.size = m.sizes.get();
    if (ready(m.job)) {
        m.no = m.job.get(), m.over = true, m.open = true;
        log::info("maps: " + path_utf8(m.live.filename()) + (m.back ? " brought back: " : " moved to " + path_utf8(m.to) + ": ") + (m.no.empty() ? "done" : m.no));
        pl().again = true;
        refresh_browser();
    }
    if (!m.open) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(600.f, 0.f));
    if (browser_is_open()) ImGui::SetNextWindowFocus(); // (in front of the full-screen list)
    const bool running = m.job.valid();
    if (!ImGui::Begin((std::string(m.back ? tr_lit("Traer el mapa a OMSI") : tr_lit("Mover el mapa a otro disco")) + "###feditor_map_move").c_str(), running ? nullptr : &m.open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::End();
        return;
    }
    ImGui::TextUnformatted(path_utf8(m.live.filename()).c_str());
    if (running) {
        says(tr_lit("Copiando y comparando. No abras el mapa ni OMSI hasta que termine."), theme::muted);
        ImGui::ProgressBar(m.at.at, ImVec2(-1.f, 0.f));
        ImGui::BeginDisabled(m.at.stop);
        if (ImGui::Button(tr_lit("Cancelar"))) m.at.stop = true;
        ImGui::EndDisabled();
    } else if (m.over) {
        if (!m.no.empty()) says(m.no, theme::danger);
        else {
            says(m.back ? tr_lit("Listo: el mapa está otra vez en la carpeta de OMSI.") : tr_lit("Listo: el mapa está en el otro disco y OMSI lo sigue viendo."), theme::success);
            if (!m.at.left.empty()) says(std::string(tr_lit("No se borró esta carpeta, hacelo a mano si no la usás:")) + " " + path_utf8(m.at.left), theme::warning);
        }
        if (ImGui::Button(tr_lit("Cerrar"))) m.open = false;
    } else {
        std::error_code ec;
        std::string no;
        if (const auto now = live_map_dir(); !now.empty() && fs::equivalent(now, m.live, ec)) no = tr_lit("Ese mapa está abierto en el editor: abrí otro primero.");
        else if (map::workspace_open_elsewhere(m.live)) no = tr_lit("El mapa está abierto en otra ventana de Feditor: cerrala primero.");
        else if (routegen::global_job().running()) no = tr_lit("Se está generando un mapa: esperá a que termine.");
        if (m.back) says(std::string(tr_lit("Ahora está en:")) + " " + path_utf8(m.real), theme::muted);
        else {
            says(m.to.empty() ? std::string(tr_lit("Elegí una carpeta en otro disco.")) : std::string(tr_lit("Va a:")) + " " + path_utf8(m.to / m.live.filename()), theme::muted);
            if (ImGui::Button(tr_lit("Elegir la carpeta…")))
                if (const auto dir = ask_folder()) {
                    m.to = *dir;
                    measure();
                    if (const auto w = el::problem(m.root, m.to); !w.empty()) m.why = w;
                    else m.why = el::hint(m.root, m.to);
                }
        }
        if (m.size) {
            ImGui::Text("%s %s", tr_lit("Ocupa:"), size_of(m.size->first).c_str());
            if (m.size->second) ImGui::SameLine(), ImGui::Text("·  %s %s", tr_lit("Libre donde va:"), size_of(*m.size->second).c_str());
        } else if (m.sizes.valid()) ImGui::TextDisabled("%s", tr_lit("Mirando el espacio de los discos…"));
        says(tr_lit("Se copia, se compara con el original y recién entonces se cambia. Cerrá OMSI antes de empezar."), theme::muted);
        if (!m.why.empty()) says(m.why, theme::warning);
        if (!no.empty()) says(no, theme::danger);
        ImGui::BeginDisabled(!no.empty() || (!m.back && m.to.empty()));
        if (ImGui::Button(m.back ? tr_lit("Traerlo") : tr_lit("Moverlo"), ImVec2(160.f, 0.f))) {
            m.at.at = 0.f, m.at.stop = false, m.at.left.clear();
            m.job = std::async(std::launch::async, [&m, root = m.root, live = m.live, to = m.to, back = m.back]() -> std::string {
                try {
                    return back ? el::bring_back(root, live, m.at) : el::move_out(root, live, to, m.at);
                } catch (const std::exception& e) {
                    return e.what();
                }
            });
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cancelar"))) m.open = false;
    }
    ImGui::End();
}

} // namespace omsi::ui::map_hub
