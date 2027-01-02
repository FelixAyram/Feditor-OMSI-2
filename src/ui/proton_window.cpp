// "Convert maps and buses": what is converted, the game it is of and the one it goes to. Proton Bus Simulator is the one
// there is (omsi/proton_map.hpp, omsi/proton_bus.hpp); another game is a row of kGames, its draw in draw_pair and nothing else.
#include "ui/map_hub.hpp"

#include "beamng/bng_session.hpp"
#include "beamng/bng_vfs.hpp"
#include "omsi/beamng_map.hpp"
#include "omsi/ets2_map.hpp"
#include "omsi/export_papers.hpp"
#include "omsi/map_create.hpp"
#include "omsi/options.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/proton_bus.hpp"
#include "omsi/proton_map.hpp"
#include "ui/i18n.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cctype>
#include <fstream>
#include <future>
#include <iterator>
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
    bool bus = false;       // what is converted: a map, or a bus
    int of_game = 0, to_game = 1; // of kGames
    // out
    fs::path of;        // the map the list is of
    fs::path from;      // the installed map picked here (empty: the open one)
    std::vector<fs::path> installed;
    bool from_game = false; // the folder picked was the game's
    struct Read { std::vector<pb::RouteInfo> routes; bool own = false; };
    std::future<Read> reading;
    bool own = false;       // laid out by Feditor: its streets are its own
    std::vector<pb::RouteInfo> routes;
    std::set<std::string> on, buses; // those taken along; with the game's buses on them
    std::vector<std::pair<fs::path, bool>> ai; // folders with AI bus models, and whether they go along
    bool all = false;   // also the other lines' and the depot's
    char name[64]{};
    fs::path mods;
    int width = 150;
    bool traffic = true, people = true, trees = true, others = false;
    // in
    std::vector<fs::path> maps;
    int pick = -1;
    struct Found { std::vector<fs::path> maps; fs::path mods; bool game = false, bad = false; fs::path pick; };
    std::future<Found> scan;
    bool bad = false;       // the path pasted is no folder and no map
    char path[512]{};
    // the window that asks for a folder runs beside the editor
    struct Asked { std::atomic<bool> done{false}; fs::path out; };
    std::shared_ptr<Asked> asked;
    int asked_for = 0;      // 0 the mods' folder, 1 a map, 2 AI buses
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

void take_other(int what, const fs::path& p); // (the other games: detail/other_games_tab.inc.cpp)
// a folder, or a file: 1 a .map.txt, 2 a .zip, 3 a mod of ETS2. On a thread of its own: the editor goes on meanwhile.
fs::path ask(int file, HWND over) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    fs::path out;
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
        DWORD o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_FORCEFILESYSTEM | (file ? 0u : static_cast<DWORD>(FOS_PICKFOLDERS)));
        const COMDLG_FILTERSPEC f = file == 2 ? COMDLG_FILTERSPEC{L"BeamNG (*.zip)", L"*.zip"} : file == 3 ? COMDLG_FILTERSPEC{L"Euro Truck Simulator 2 (*.scs;*.zip)", L"*.scs;*.zip"} : COMDLG_FILTERSPEC{L"Proton Bus (*.map.txt)", L"*.map.txt"};
        if (file) d->SetFileTypes(1, &f);
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->Show(over)) && SUCCEEDED(d->GetResult(&it))) {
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

void ask_for(int what) {
    auto& s = st();
    if (s.asked) return;
    s.asked = std::make_shared<State::Asked>();
    s.asked_for = what;
    std::thread([a = s.asked, what, over = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw)] {
        a->out = ask(what == 1 ? 1 : what == 3 ? 2 : what == 5 ? 3 : 0, over);
        a->done = true;
    }).detach();
}

// The folder picked stays for the next time.
fs::path kPrefs() { return options::editor_ui_prefs_path().parent_path() / "feditor_proton.txt"; }
fs::path out_base; // where maps taken to ETS2 and BeamNG go
void keep_mods() {
    std::ofstream out(kPrefs(), std::ios::trunc);
    out << "mods=" << path_utf8(st().mods) << "\n";
    if (!out_base.empty()) out << "out=" << path_utf8(out_base) << "\n";
}
fs::path kept_mods() {
    std::ifstream in(kPrefs());
    std::string l;
    std::error_code ec;
    fs::path mods;
    while (std::getline(in, l)) {
        if (l.starts_with("mods=") && l.size() > 5 && fs::is_directory(fs::u8path(l.substr(5)), ec)) mods = fs::u8path(l.substr(5));
        if (l.starts_with("out=") && l.size() > 4) out_base = fs::u8path(l.substr(4));
    }
    return mods;
}

void list_installed() {
    auto& s = st();
    s.installed.clear();
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(maps_folder(), ec))
        if (std::error_code e2; fs::exists(e.path() / "global.cfg", e2)) s.installed.push_back(e.path());
    std::sort(s.installed.begin(), s.installed.end());
}

bool is_map(const fs::path& p) {
    auto n = path_utf8(p.filename());
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return n.ends_with(".map.txt");
}
// The maps in a folder and a few levels below it (not into the maps themselves).
void maps_in(const fs::path& d, int deep, std::vector<fs::path>& out, int& looked) {
    std::error_code ec;
    std::vector<fs::path> below;
    const auto had = out.size();
    for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && ++looked < 20000; it.increment(ec)) {
        std::error_code e2;
        if (it->is_directory(e2)) below.push_back(it->path());
        else if (is_map(it->path())) out.push_back(it->path());
    }
    if (deep > 0 && out.size() == had)
        for (const auto& b : below) maps_in(b, deep - 1, out, looked);
}
// Looks for maps in the folder given (or takes the one map given), and always where the game keeps its mods too.
void look_in(const fs::path& given) {
    auto& s = st();
    if (s.scan.valid()) return;
    s.scan = std::async(std::launch::async, [given, mods = s.mods] {
        State::Found f;
        std::error_code ec;
        f.mods = mods;
        int looked = 0;
        if (!given.empty()) {
            if (fs::is_directory(given, ec)) {
                f.mods = pb::mods_dir_of(given, &f.game);
                maps_in(given, 3, f.maps, looked);
            } else if (fs::is_regular_file(given, ec) && is_map(given)) f.pick = given, f.maps.push_back(given);
            else f.bad = true;
        }
        for (const auto& d : {f.mods, pb::find_mods_dir()}) maps_in(d / "maps", 0, f.maps, looked);
        for (auto& m : f.maps) m = m.lexically_normal().make_preferred();
        f.pick = f.pick.lexically_normal().make_preferred();
        std::sort(f.maps.begin(), f.maps.end());
        f.maps.erase(std::unique(f.maps.begin(), f.maps.end()), f.maps.end());
        return f;
    });
}
std::string map_name(const fs::path& p) { return path_utf8(p.stem().stem()); }

void choose(int i) {
    auto& s = st();
    s.pick = i;
    std::snprintf(s.folder, sizeof(s.folder), "%s", ("Proton " + pb::clean_name(map_name(s.maps[static_cast<std::size_t>(i)]))).c_str());
}

// The models in a folder of AI buses: its subfolders, or itself.
void take_ai(const fs::path& d) {
    auto& s = st();
    std::error_code ec;
    std::vector<fs::path> v;
    for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        if (std::error_code e2; it->is_directory(e2)) v.push_back(it->path());
        else if (it->path().extension() == ".bus") {
            v = {d};
            break;
        }
    for (const auto& p : v)
        if (std::none_of(s.ai.begin(), s.ai.end(), [&](const auto& a) { return a.first == p; })) s.ai.emplace_back(p, true);
}

// What came back from the window that asks and from the search.
void collect() {
    auto& s = st();
    if (s.asked && s.asked->done) {
        const auto p = s.asked->out;
        s.asked.reset();
        if (!p.empty()) {
            if (s.asked_for == 2) take_ai(p);
            else if (s.asked_for > 2) take_other(s.asked_for, p);
            else {
                std::snprintf(s.path, sizeof(s.path), "%s", path_utf8(p).c_str());
                look_in(p);
            }
        }
    }
    if (s.scan.valid() && s.scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto f = s.scan.get();
        s.bad = f.bad, s.from_game = f.game, s.maps = std::move(f.maps), s.pick = -1;
        if (f.mods != s.mods) s.mods = f.mods, keep_mods();
        if (!f.pick.empty())
            if (const auto it = std::find(s.maps.begin(), s.maps.end(), f.pick); it != s.maps.end()) choose(static_cast<int>(it - s.maps.begin()));
    }
}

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

// Whether a map was laid out by Feditor (its streets are its own).
bool by_feditor(const fs::path& map) {
    std::error_code ec;
    int own = 0, all = 0, files = 0;
    for (const auto& e : fs::directory_iterator(map, ec)) {
        if (e.path().extension() != ".map" || ++files > 40) continue;
        std::ifstream in(e.path(), std::ios::binary);
        std::string t((std::istreambuf_iterator<char>(in)), {});
        if (t.size() > 2 && t[0] == '\xff' && t[1] == '\xfe') std::erase(t, '\0'); // (UTF-16)
        for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (std::size_t at = 0; (at = t.find(".sli", at)) != std::string::npos; at += 4) {
            const auto from = t.rfind('\n', at);
            const auto line = t.substr(from == std::string::npos ? 0 : from + 1, at - (from == std::string::npos ? 0 : from + 1));
            ++all;
            own += line.find("\\feditor") != std::string::npos || line.find("\\f4_") != std::string::npos ? 1 : 0;
        }
    }
    return own * 2 > all;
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
    ImGui::BeginDisabled(busy || s.asked || s.scan.valid());
    ImGui::SetNextItemWidth((std::max)(160.f, ImGui::GetContentRegionAvail().x - 250.f));
    bool go = ImGui::InputTextWithHint("##path", tr_lit("Pegá acá la ruta de una carpeta o de un .map.txt"), s.path, sizeof(s.path), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    go |= ImGui::Button(tr_lit("Buscar ahí"));
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Elegir carpeta…"))) ask_for(0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Podés elegir la carpeta donde está el juego, o la de mods."));
    ImGui::EndDisabled();
    if (go) {
        std::string p = s.path;
        while (!p.empty() && (p.back() == ' ' || p.back() == '"' || p.back() == '\r' || p.back() == '\n')) p.pop_back();
        p.erase(0, p.find_first_not_of(" \"") == std::string::npos ? p.size() : p.find_first_not_of(" \""));
        if (!p.empty()) look_in(fs::u8path(p));
    }
    if (s.scan.valid()) ImGui::TextUnformatted(tr_lit("Buscando mapas…"));
    else if (s.bad) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Esa ruta no existe o no es una carpeta ni un .map.txt."));
    ImGui::TextWrapped("%s", path_utf8(s.mods).c_str());
    if (s.from_game) ImGui::TextDisabled("%s", tr_lit("Encontré el juego ahí. Proton lee los mapas de esta carpeta."));
}

bool bus_job = false; // the job that runs, or ran, is a bus (its tab shows it)

void draw_out(bool busy) {
    auto& s = st();
    const auto dir = s.from.empty() ? live_map_dir() : s.from;
    ImGui::BeginDisabled(busy || s.reading.valid());
    ImGui::SetNextItemWidth(340.f);
    if (ImGui::BeginCombo(tr_lit("Mapa de OMSI"), dir.empty() ? tr_lit("Elegí un mapa") : path_utf8(dir.filename()).c_str(), ImGuiComboFlags_HeightLarge)) {
        for (const auto& m : s.installed)
            if (ImGui::Selectable(path_utf8(m.filename()).c_str(), m == dir)) s.from = m;
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (dir.empty()) return;
    if (s.of != dir && !s.reading.valid()) {
        s.of = dir;
        s.routes.clear(), s.on.clear(), s.buses.clear();
        std::snprintf(s.name, sizeof(s.name), "%s", pb::clean_name(path_utf8(dir.filename())).c_str());
        s.reading = std::async(std::launch::async, [dir] { return State::Read{pb::list_routes(dir), by_feditor(dir)}; });
    }
    if (s.reading.valid() && s.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto got = s.reading.get();
        s.routes = std::move(got.routes), s.own = got.own;
        s.others = !s.own; // (of a map made by somebody else nearly nothing would be left)
        s.all = std::none_of(s.routes.begin(), s.routes.end(), [](const auto& r) { return r.own; });
        for (const auto& r : s.routes)
            if (r.own && s.on.size() < 2) s.on.insert(r.trip), s.buses.insert(r.trip);
    }
    ImGui::TextWrapped("%s", tr_lit("Lleva un mapa de OMSI a Proton Bus Simulator: calles, casas, árboles, tráfico, paradas con gente y el recorrido en el GPS. Se usa lo que está guardado."));
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr_lit("Recorridos (Proton carga el mapa entero: mejor pocos)"));
    if (s.reading.valid()) ImGui::TextUnformatted(tr_lit("Leyendo los horarios..."));
    else if (s.routes.empty()) ImGui::TextWrapped("%s", tr_lit("Este mapa no tiene líneas con horario, y Proton necesita al menos un recorrido."));
    else {
        ImGui::BeginChild("##routes", ImVec2(0.f, 170.f), ImGuiChildFlags_Borders);
        for (const auto& r : s.routes) {
            if (!r.own && !s.all) continue;
            char b[300], ev[64] = "";
            if (r.every) std::snprintf(ev, sizeof(ev), tr_lit("cada %d min"), r.every);
            std::snprintf(b, sizeof(b), r.every ? "%s  %s   (%.1f km, %s)" : "%s  %s   (%.1f km)", r.line.c_str(), r.terminus.c_str(), r.km, ev);
            bool on = s.on.count(r.trip) > 0;
            ImGui::PushID(r.trip.c_str());
            if (ImGui::Checkbox(b, &on)) on ? void(s.on.insert(r.trip)) : void(s.on.erase(r.trip));
            if (ImGui::IsItemHovered() && !r.departures.empty()) {
                std::string t;
                for (std::size_t i = 0; i < r.departures.size() && i < 120; ++i) {
                    char c[16];
                    std::snprintf(c, sizeof(c), "%02d:%02d", r.departures[i] / 60, r.departures[i] % 60);
                    t += (i ? i % 10 ? "  " : "\n" : "") + std::string(c);
                }
                ImGui::SetTooltip("%s", t.c_str());
            }
            if (on) {
                bool bus = s.buses.count(r.trip) > 0;
                ImGui::SameLine((std::max)(ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 16.f, ImGui::GetWindowWidth() - 170.f));
                if (ImGui::Checkbox(tr_lit("Buses de IA"), &bus)) bus ? void(s.buses.insert(r.trip)) : void(s.buses.erase(r.trip));
            }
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
    if (!s.others && !s.own && !s.reading.valid()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", tr_lit("Este mapa usa calles y objetos de otros autores: sin esa opción sale casi vacío."));
        ImGui::PopStyleColor();
    }
    if (s.others) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", tr_lit("Sólo si tenés permiso de sus autores. Los objetos protegidos no se llevan nunca."));
        ImGui::PopStyleColor();
    }
    if (ImGui::CollapsingHeader(tr_lit("Horarios y buses de IA"))) {
        ImGui::TextWrapped("%s", tr_lit("Proton no maneja horarios: las salidas van en la imagen de cada recorrido y en horarios.txt, y los buses de IA salen con esa frecuencia. El juego elige al azar el modelo entre los del mapa; no deja fijar uno por línea."));
        ImGui::BeginDisabled(busy || s.asked);
        if (ImGui::Button(tr_lit("Agregar modelos de buses de IA…"))) ask_for(2);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr_lit("Una carpeta aibuses_v1 o la de un bus de IA. Sin ninguno salen los que trae el juego."));
        for (auto& [p, take] : s.ai) {
            ImGui::PushID(&take);
            ImGui::Checkbox(path_utf8(p.filename()).c_str(), &take);
            ImGui::PopID();
        }
    }
    ImGui::Spacing();
    draw_mods(busy);
    ImGui::SetNextItemWidth(300.f);
    ImGui::InputText(tr_lit("Nombre del mapa nuevo"), s.name, sizeof(s.name));
    ImGui::BeginDisabled(busy || s.on.empty() || !s.name[0] || s.mods.empty());
    if (ImGui::Button(tr_lit("Exportar a Proton Bus"), ImVec2(-1.f, 32.f))) {
        pb::ExportOptions o;
        o.omsi_root = dir.parent_path().parent_path(), o.map_dir = dir, o.mods_dir = s.mods, o.name = s.name;
        for (const auto& r : s.routes)
            if (s.on.count(r.trip)) {
                o.trips.push_back(r.trip);
                if (s.buses.count(r.trip)) o.bus_trips.push_back(r.trip);
            }
        for (const auto& [p, take] : s.ai)
            if (take) o.ai_buses.push_back(p);
        o.corridor_m = static_cast<float>(s.width);
        o.traffic = s.traffic, o.people = s.people, o.trees = s.trees, o.others = s.others;
        start(true, [o](pb::Progress& p) { pb::run_export(o, p); });
        bus_job = false;
    }
    ImGui::EndDisabled();
    if (s.job && s.job_out && !bus_job) draw_job();
}

void draw_in(bool busy) {
    auto& s = st();
    ImGui::TextWrapped("%s", tr_lit("Hace un mapa de OMSI con uno de Proton Bus: se maneja en Feditor, openOMSI y OMSI 2, con sus paradas y una línea por cada recorrido del GPS."));
    ImGui::Spacing();
    draw_mods(busy);
    ImGui::BeginChild("##maps", ImVec2(0.f, 170.f), ImGuiChildFlags_Borders);
    if (s.maps.empty()) ImGui::TextWrapped("%s", tr_lit("En esa carpeta no hay mapas de Proton. También podés buscar uno con el botón de abajo."));
    for (int i = 0; i < static_cast<int>(s.maps.size()); ++i) {
        ImGui::PushID(i);
        if (ImGui::Selectable(map_name(s.maps[static_cast<std::size_t>(i)]).c_str(), s.pick == i)) choose(i);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_utf8(s.maps[static_cast<std::size_t>(i)]).c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::TextDisabled("%s", tr_lit("Los mapas que trae el juego están dentro de sus propios archivos y no se pueden convertir: sólo los de mods."));
    ImGui::BeginDisabled(busy || s.asked || s.scan.valid());
    if (ImGui::Button(tr_lit("Buscar…"))) ask_for(1);
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(300.f);
    ImGui::InputText(tr_lit("Nombre del mapa nuevo"), s.folder, sizeof(s.folder));
    draw_map_place(false);
    ImGui::Checkbox(tr_lit("Tráfico"), &s.traffic);
    ImGui::TextDisabled("%s", tr_lit("El mapa sigue siendo de su autor: para publicarlo hace falta su permiso."));
    const auto why = s.folder[0] ? map::invalid_map_folder_reason(omsi_root_for_merge(), s.folder) : std::string();
    if (!why.empty() && !busy && !(s.job && !s.job_out && s.job->done)) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit(why.c_str()));
    ImGui::BeginDisabled(busy || s.pick < 0 || !s.folder[0] || !why.empty());
    if (ImGui::Button(tr_lit("Importar de Proton Bus"), ImVec2(-1.f, 32.f))) {
        pb::ImportOptions o;
        o.omsi_root = omsi_root_for_merge(), o.map_txt = s.maps[static_cast<std::size_t>(s.pick)], o.folder = s.folder, o.traffic = s.traffic;
        start(false, [o](pb::Progress& p) { pb::run_import(o, p); });
        bus_job = false;
    }
    ImGui::EndDisabled();
    if (s.job && !s.job_out && !bus_job) draw_job();
}

#include "ui/detail/proton_bus_tab.inc.cpp"
#include "ui/detail/other_games_tab.inc.cpp"
#include "ui/detail/game_export_tab.inc.cpp"

// The games. One that is not ready is not shown; one end is always OMSI.
struct Game { const char* name; bool maps, buses, from = true; }; // from: also from it to OMSI
constexpr Game kGames[] = {
    {"OMSI 2", true, true},
    {"Proton Bus", true, true},
    {"Euro Truck Simulator 2", true, false, false},
    {"BeamNG.drive", true, false, false},
};
constexpr int kOmsi = 0, kProton = 1, kEts = 2, kBeamng = 3;
// From ETS2 and BeamNG is there but not offered yet: their maps have still to be seen right. FEDITOR_TEST_GAMES shows it.
bool offered_from(int game) {
    static const bool s_all = std::getenv("FEDITOR_TEST_GAMES") != nullptr;
    return kGames[game].from || s_all;
}

bool pick_game(const char* id, int& at, float w, bool into) {
    bool changed = false;
    const auto& s = st();
    ImGui::SetNextItemWidth(w);
    if (ImGui::BeginCombo(id, kGames[at].name)) {
        for (int i = 0; i < static_cast<int>(std::size(kGames)); ++i)
            if ((into || offered_from(i)) && (s.bus ? kGames[i].buses : kGames[i].maps) && ImGui::Selectable(kGames[i].name, i == at) && i != at) at = i, changed = true;
        ImGui::EndCombo();
    }
    return changed;
}

// What is converted, from which game and into which
void draw_which(bool busy) {
    auto& s = st();
    const float gap = ImGui::GetStyle().ItemSpacing.x, all = ImGui::GetContentRegionAvail().x, half = (all - gap) * 0.5f;
    ImGui::BeginDisabled(busy);
    for (const bool bus : {false, true}) {
        if (bus) ImGui::SameLine();
        const bool on = s.bus == bus;
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button(bus ? tr_lit("Un bus") : tr_lit("Un mapa"), ImVec2(half, 34.f))) s.bus = bus;
        if (on) ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    const float swap = 46.f, w = (all - swap - gap * 2.f) * 0.5f;
    const float x0 = ImGui::GetCursorPosX();
    ImGui::TextDisabled("%s", tr_lit("Del juego"));
    ImGui::SameLine(x0 + w + swap + gap * 2.f);
    ImGui::TextDisabled("%s", tr_lit("Al juego"));
    const int was_of = s.of_game, was_to = s.to_game;
    const bool a = pick_game("##of", s.of_game, w, false);
    ImGui::SameLine();
    ImGui::BeginDisabled(!offered_from(s.to_game));
    const bool turn = ImGui::Button("<->", ImVec2(swap, 0.f));
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Dar vuelta: convertir en el otro sentido"));
    ImGui::SameLine();
    const bool b = pick_game("##to", s.to_game, w, true);
    ImGui::EndDisabled();
    if (s.bus && (!kGames[s.of_game].buses || !kGames[s.to_game].buses)) s.of_game = kProton, s.to_game = kOmsi; // (buses only to and from Proton)
    if (turn) std::swap(s.of_game, s.to_game);
    else if (a && s.of_game == was_to) s.to_game = was_of;
    else if (b && s.to_game == was_of) s.of_game = was_to;
    else if (a && s.of_game != kOmsi) s.to_game = kOmsi; // (from one game to another goes through OMSI: in two steps)
    else if (b && s.to_game != kOmsi) s.of_game = kOmsi;
    ImGui::Separator();
    ImGui::Spacing();
}

void draw_pair(bool busy) {
    auto& s = st();
    const int other = s.of_game == kOmsi ? s.to_game : s.of_game;
    if (s.of_game == kOmsi && other >= kEts) return draw_game_out(busy, other == kEts);
    if (other == kBeamng) return draw_beamng_in(busy);
    if (other == kEts) return draw_ets_in(busy);
    if (other != kProton) return;
    if (s.bus) draw_bus_tab(busy, s.of_game == kOmsi ? 1 : 0);
    else if (s.of_game == kOmsi) draw_out(busy);
    else draw_in(busy);
}

} // namespace

void open_proton_window(bool import) { open_convert_window(false, import); }
void open_convert_window(bool buses, bool to_omsi) {
    auto& s = st();
    s.open = s.focus = true;
    if (!(s.job && !s.job->done) && !others_busy()) s.bus = buses, s.of_game = to_omsi ? kProton : kOmsi, s.to_game = to_omsi ? kOmsi : kProton;
    if (s.mods.empty()) s.mods = kept_mods();
    if (s.mods.empty()) s.mods = pb::find_mods_dir();
    look_in({});
    list_installed();
}
bool proton_window_open() { return st().open; }

void draw_proton_window() {
    auto& s = st();
    static const char* s_test = std::getenv("FEDITOR_TEST_GAMES");
    if (s_test && ImGui::GetTime() > 15.0) {
        std::string t;
        for (const char* p = std::exchange(s_test, nullptr);; ++p)
            if (!*p || *p == '|') {
                g_test.push_back(std::exchange(t, {}));
                if (!*p) break;
            } else t += *p;
        open_convert_window(false, true);
        s.of_game = g_test[0] == "ets2" ? kEts : kBeamng;
        if (g_test.size() > 1 && !g_test[1].empty()) {
            if (s.of_game == kEts) ot().ets = bng::find_steam_game("Euro Truck Simulator 2", {"base_map.scs", "base.scs"});
            take_other(s.of_game == kEts ? kAskEts : kAskLevel, fs::u8path(g_test[1]));
        }
    }
    collect();
    if (!s.open) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2((std::min)(620.f, vp->Size.x - 20.f), (std::min)(720.f, vp->Size.y - 60.f)), ImGuiCond_Appearing);
    if (std::exchange(s.focus, false)) ImGui::SetNextWindowFocus();
    const std::string title = std::string(tr_lit("Convertir mapas y buses")) + "###feditor_proton";
    if (ImGui::Begin(title.c_str(), &s.open, ImGuiWindowFlags_NoCollapse)) {
        const bool busy = (s.job && !s.job->done) || others_busy();
        draw_which(busy);
        draw_pair(busy);
    }
    ImGui::End();
}

} // namespace omsi::ui::map_hub
