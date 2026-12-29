// "Proton Bus": the open map out to Proton Bus Simulator, and a Proton map in as an OMSI one (omsi/proton_map.hpp).
#include "ui/map_hub.hpp"

#include "omsi/map_create.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/proton_map.hpp"
#include "ui/i18n.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <future>
#include <memory>
#include <set>
#include <thread>
#include <vector>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace pb = omsi::proton;
using i18n::tr_lit;

namespace {

struct State {
    bool open = false, focus = false;
    int tab = 0, go = -1;
    // out
    fs::path of;        // the map the list is of
    std::future<std::vector<pb::RouteInfo>> reading;
    std::vector<pb::RouteInfo> routes;
    std::set<std::string> on;
    bool all = false;   // also the other lines' and the depot's
    char name[64]{};
    fs::path mods;
    int width = 150;
    bool traffic = true, people = true, trees = true, others = false;
    // in
    std::vector<fs::path> maps;
    int pick = -1;
    char folder[64]{};
    // the one that runs, or ran
    std::unique_ptr<pb::Progress> job;
    std::thread th;
    bool job_out = true;
    ~State() {
        if (job) job->cancel = true;
        if (th.joinable()) th.join();
    }
};
State& st() {
    static State s;
    return s;
}

// a folder, or (file) a .map.txt
fs::path ask(bool file) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    fs::path out;
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
        DWORD o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_FORCEFILESYSTEM | (file ? 0u : static_cast<DWORD>(FOS_PICKFOLDERS)));
        const COMDLG_FILTERSPEC f{L"Proton Bus (*.map.txt)", L"*.map.txt"};
        if (file) d->SetFileTypes(1, &f);
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->Show(GetActiveWindow())) && SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) out = p;
            CoTaskMemFree(p);
            it->Release();
        }
        d->Release();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return out;
}

void list_maps() {
    auto& s = st();
    s.maps.clear();
    s.pick = -1;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(s.mods / "maps", ec))
        if (path_utf8(e.path().filename()).ends_with(".map.txt")) s.maps.push_back(e.path());
    std::sort(s.maps.begin(), s.maps.end());
}
std::string map_name(const fs::path& p) { return path_utf8(p.stem().stem()); }

template <class F> void start(bool out, F&& f) {
    auto& s = st();
    if (s.th.joinable()) s.th.join();
    s.job = std::make_unique<pb::Progress>();
    s.job_out = out;
    s.th = std::thread([f = std::forward<F>(f), p = s.job.get()] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        f(*p);
    });
}

void draw_job() {
    auto& s = st();
    if (!s.job) return;
    auto& p = *s.job;
    std::lock_guard<std::mutex> lk(p.mu);
    ImGui::Separator();
    if (!p.done) {
        ImGui::TextWrapped("%s", p.stage.c_str());
        ImGui::ProgressBar(p.frac, ImVec2(-1.f, 0.f));
        if (ImGui::Button(tr_lit("Detener"))) p.cancel = true;
        return;
    }
    if (!p.ok) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", p.cancel ? tr_lit("Cancelado") : p.error.c_str());
        ImGui::PopStyleColor();
        return;
    }
    ImGui::TextColored(theme::rgb(theme::success), "%s", s.job_out ? tr_lit("Listo: el mapa ya está en Proton Bus.") : tr_lit("Listo: el mapa ya está en OMSI."));
    if (s.job_out) ImGui::TextWrapped("%s", tr_lit("En el juego: Nueva partida, elegí el bus y buscá el mapa por su nombre. Cada recorrido es una entrada."));
    for (const auto& n : p.notes) ImGui::BulletText("%s", n.c_str());
    if (s.job_out) {
        if (ImGui::Button(tr_lit("Abrir carpeta"))) ShellExecuteW(nullptr, L"open", p.out.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (ImGui::Button(tr_lit("Abrir el mapa"))) request_open_map(p.out), s.open = false;
}

void draw_mods(bool busy) {
    auto& s = st();
    ImGui::TextDisabled("%s", tr_lit("Carpeta de mods de Proton Bus"));
    ImGui::BeginDisabled(busy);
    if (ImGui::Button(tr_lit("Elegir carpeta…")))
        if (const auto p = ask(false); !p.empty()) s.mods = p, list_maps();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextWrapped("%s", path_utf8(s.mods).c_str());
}

void draw_out(bool busy) {
    auto& s = st();
    const auto dir = live_map_dir();
    if (dir.empty()) {
        ImGui::TextWrapped("%s", tr_lit("Abrí primero el mapa que querés llevar a Proton Bus."));
        return;
    }
    if (s.of != dir && !s.reading.valid()) {
        s.of = dir;
        s.routes.clear(), s.on.clear();
        std::snprintf(s.name, sizeof(s.name), "%s", pb::clean_name(path_utf8(dir.filename())).c_str());
        s.reading = std::async(std::launch::async, [dir] { return pb::list_routes(dir); });
    }
    if (s.reading.valid() && s.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        s.routes = s.reading.get();
        s.all = std::none_of(s.routes.begin(), s.routes.end(), [](const auto& r) { return r.own; });
        for (const auto& r : s.routes)
            if (r.own && s.on.size() < 2) s.on.insert(r.trip);
    }
    ImGui::TextWrapped("%s", tr_lit("Lleva el mapa abierto a Proton Bus Simulator: calles, casas, árboles, tráfico, paradas con gente y el recorrido en el GPS. Se usa lo que está guardado."));
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr_lit("Recorridos (Proton carga el mapa entero: mejor pocos)"));
    if (s.reading.valid()) ImGui::TextUnformatted(tr_lit("Leyendo los horarios..."));
    else if (s.routes.empty()) ImGui::TextWrapped("%s", tr_lit("Este mapa no tiene líneas con horario, y Proton necesita al menos un recorrido."));
    else {
        ImGui::BeginChild("##routes", ImVec2(0.f, 170.f), ImGuiChildFlags_Borders);
        for (const auto& r : s.routes) {
            if (!r.own && !s.all) continue;
            char b[300];
            std::snprintf(b, sizeof(b), "%s  %s   (%.1f km)", r.line.c_str(), r.terminus.c_str(), r.km);
            bool on = s.on.count(r.trip) > 0;
            ImGui::PushID(r.trip.c_str());
            if (ImGui::Checkbox(b, &on)) on ? void(s.on.insert(r.trip)) : void(s.on.erase(r.trip));
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::Checkbox(tr_lit("Mostrar también las otras líneas"), &s.all);
    }
    ImGui::SetNextItemWidth(220.f);
    ImGui::SliderInt(tr_lit("Ancho alrededor del recorrido"), &s.width, 60, 400, "%d m");
    ImGui::Checkbox(tr_lit("Tráfico"), &s.traffic), ImGui::SameLine();
    ImGui::Checkbox(tr_lit("Peatones"), &s.people), ImGui::SameLine();
    ImGui::Checkbox(tr_lit("Árboles"), &s.trees);
    ImGui::Checkbox(tr_lit("Incluir objetos y calles de otros autores"), &s.others);
    if (s.others) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", tr_lit("Sólo si tenés permiso de sus autores. Los objetos protegidos no se llevan nunca."));
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    draw_mods(busy);
    ImGui::SetNextItemWidth(300.f);
    ImGui::InputText(tr_lit("Nombre del mapa nuevo"), s.name, sizeof(s.name));
    ImGui::BeginDisabled(busy || s.on.empty() || !s.name[0] || s.mods.empty());
    if (ImGui::Button(tr_lit("Exportar a Proton Bus"), ImVec2(-1.f, 32.f))) {
        pb::ExportOptions o;
        o.omsi_root = omsi_root_for_merge(), o.map_dir = dir, o.mods_dir = s.mods, o.name = s.name;
        for (const auto& r : s.routes)
            if (s.on.count(r.trip)) o.trips.push_back(r.trip);
        o.corridor_m = static_cast<float>(s.width);
        o.traffic = s.traffic, o.people = s.people, o.trees = s.trees, o.others = s.others;
        start(true, [o](pb::Progress& p) { pb::run_export(o, p); });
    }
    ImGui::EndDisabled();
    if (s.job && s.job_out) draw_job();
}

void draw_in(bool busy) {
    auto& s = st();
    ImGui::TextWrapped("%s", tr_lit("Hace un mapa de OMSI con uno de Proton Bus: se maneja en Feditor, openOMSI y OMSI 2, con sus paradas y una línea por cada recorrido del GPS."));
    ImGui::Spacing();
    draw_mods(busy);
    ImGui::BeginChild("##maps", ImVec2(0.f, 170.f), ImGuiChildFlags_Borders);
    if (s.maps.empty()) ImGui::TextWrapped("%s", tr_lit("En esa carpeta no hay mapas de Proton. También podés buscar uno con el botón de abajo."));
    const auto choose = [&](int i) {
        s.pick = i;
        std::snprintf(s.folder, sizeof(s.folder), "%s", ("Proton " + pb::clean_name(map_name(s.maps[static_cast<std::size_t>(i)]))).c_str());
    };
    for (int i = 0; i < static_cast<int>(s.maps.size()); ++i) {
        ImGui::PushID(i);
        if (ImGui::Selectable(map_name(s.maps[static_cast<std::size_t>(i)]).c_str(), s.pick == i)) choose(i);
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(busy);
    if (ImGui::Button(tr_lit("Buscar…")))
        if (const auto p = ask(true); !p.empty()) {
            auto it = std::find(s.maps.begin(), s.maps.end(), p);
            if (it == s.maps.end()) s.maps.push_back(p), it = s.maps.end() - 1;
            choose(static_cast<int>(it - s.maps.begin()));
        }
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(300.f);
    ImGui::InputText(tr_lit("Nombre del mapa nuevo"), s.folder, sizeof(s.folder));
    ImGui::Checkbox(tr_lit("Tráfico"), &s.traffic);
    ImGui::TextDisabled("%s", tr_lit("El mapa sigue siendo de su autor: para publicarlo hace falta su permiso."));
    const auto why = s.folder[0] ? map::invalid_map_folder_reason(omsi_root_for_merge(), s.folder) : std::string();
    if (!why.empty() && !busy && !(s.job && !s.job_out && s.job->done)) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit(why.c_str()));
    ImGui::BeginDisabled(busy || s.pick < 0 || !s.folder[0] || !why.empty());
    if (ImGui::Button(tr_lit("Importar de Proton Bus"), ImVec2(-1.f, 32.f))) {
        pb::ImportOptions o;
        o.omsi_root = omsi_root_for_merge(), o.map_txt = s.maps[static_cast<std::size_t>(s.pick)], o.folder = s.folder, o.traffic = s.traffic;
        start(false, [o](pb::Progress& p) { pb::run_import(o, p); });
    }
    ImGui::EndDisabled();
    if (s.job && !s.job_out) draw_job();
}

} // namespace

void open_proton_window(bool import) {
    auto& s = st();
    s.open = s.focus = true;
    s.go = import ? 1 : 0;
    if (s.mods.empty()) s.mods = pb::find_mods_dir();
    list_maps();
}

void draw_proton_window() {
    auto& s = st();
    if (!s.open) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2((std::min)(620.f, vp->Size.x - 20.f), (std::min)(720.f, vp->Size.y - 60.f)), ImGuiCond_Appearing);
    if (std::exchange(s.focus, false)) ImGui::SetNextWindowFocus();
    if (ImGui::Begin("Proton Bus###feditor_proton", &s.open, ImGuiWindowFlags_NoCollapse)) {
        const bool busy = s.job && !s.job->done;
        if (ImGui::BeginTabBar("##proton_tabs")) {
            const int go = std::exchange(s.go, -1);
            if (ImGui::BeginTabItem(tr_lit("Exportar a Proton Bus"), nullptr, go == 0 ? ImGuiTabItemFlags_SetSelected : 0)) draw_out(busy), ImGui::EndTabItem();
            if (ImGui::BeginTabItem(tr_lit("Importar de Proton Bus"), nullptr, go == 1 ? ImGuiTabItemFlags_SetSelected : 0)) draw_in(busy), ImGui::EndTabItem();
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

} // namespace omsi::ui::map_hub
