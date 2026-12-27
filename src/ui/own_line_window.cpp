// «Armá tu línea», full screen: the streets and the photo; click by click where the line goes by and where it stops. The way
// between two points follows the streets the way they are driven. Kept in <OMSI>\.feditor\lineas_propias; nothing is sent
// anywhere.
#include "ui/own_line_window.hpp"

#include "omsi/map_geo_tools.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/utf8_win32.hpp"
#include "routegen/osm_data.hpp"
#include "routegen/own_line.hpp"
#include "ui/i18n.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/map_editor_imgui_panel.hpp"
#include "ui/map_hub.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <utility>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using i18n::tr_lit;
using rg::V2d;

std::string map_credit(map::SatelliteProvider photo) {
    using P = map::SatelliteProvider;
    const char* of = nullptr;
    switch (photo) {
    case P::EsriWorldImagery: of = "Esri, Maxar, Earthstar Geographics, GIS User Community"; break;
    case P::EoxSentinel2: of = "EOX Sentinel-2 cloudless (Copernicus Sentinel data)"; break;
    case P::MapTiler: of = "© MapTiler"; break;
    case P::GoogleMtSatellite:
    case P::GcmodsGoogle:
    case P::GoogleMapTiles:
    case P::GoogleStaticMaps: of = "© Google"; break;
    case P::GcmodsBing:
    case P::BingAerial: of = "© Microsoft"; break;
    case P::GeoportalPlOrto:
    case P::GeoportalPlOrtoHiRes: of = "geoportal.gov.pl, GUGiK"; break;
    case P::GcbaAerial2017: of = "GCBA"; break;
    case P::IgnArgentinaVant: of = "IGN Argentina"; break;
    default: break;
    }
    return (of ? std::string(of) + "  |  " : std::string()) + "© OpenStreetMap contributors (ODbL)";
}

namespace {

constexpr std::uint32_t kGo = 0x4FC3F7, kBack = 0xFF8A65;
constexpr double kPi = 3.14159265358979323846, kRound = 40075016.686;

ImU32 col(std::uint32_t hex, float a = 1.f) { return ImGui::ColorConvertFloat4ToU32(theme::rgb(hex, a)); }

using PhotoAt = std::tuple<int, int, int>; // zoom, x, y (as the maps of the web are cut)
struct Photos { // shared with the threads that fetch them
    std::mutex mu;
    std::map<PhotoAt, int> state; // 1 on its way, 2 there, 3 none
    int running = 0;
};

struct Drawing { // what is undone and redone: not the number nor the hours
    rg::OwnWay way[2];
    int back = 0;
    bool operator==(const Drawing&) const = default;
};

struct Mine { // a line kept in the folder
    fs::path file;
    std::string label;
};

struct Cities {
    std::vector<rg::CityHit> v;
    std::string error;
};

enum class Then { None, Save, Use, Export };

struct OwnState {
    bool open = false, focus = false;
    std::function<void(const std::vector<rg::LineVariant>&)> use;
    map::SatelliteProvider photo{};
    std::unique_ptr<rg::OwnLineJob> job;
    std::shared_ptr<const rg::OwnMap> town; // the streets there
    std::shared_ptr<const rg::OwnDrawn> drawn;
    std::uint64_t no = 0; // of the last job->set()

    rg::OwnLine line, saved;
    fs::path file; // where it is kept ("" not yet)
    std::vector<Drawing> undo, redo;

    double vx = 0, vy = 0, z = 0.05; // the point at the canvas' middle, pixels a metre
    ImVec2 canvas{800.f, 600.f};
    int tool = 0;                    // 0 the way, 1 the stops
    int way = 0;                     // 0 there, 1 back
    bool at_start = false;           // new points go before the first one
    enum Drag { kNone, kPan, kPoint, kStop, kLeg } drag = kNone;
    int grab = -1;
    Drawing before, unnamed; // as it was before what is being dragged, or typed
    ImVec2 press{};
    int lit = -1; // the stop pointed at in the list
    int every = 300;

    char city[96]{};
    std::string home; // the country looked in first
    std::future<Cities> looking;
    std::vector<rg::CityHit> hits;
    std::string city_said;

    std::vector<Mine> mine;
    fs::path to_delete;
    Then then = Then::None;      // once the way is worked out
    fs::path export_to;
    std::function<void()> after; // what goes on once the changes are kept, or let go
    bool ask = false;
    std::string said;
    bool said_bad = false;
    double said_until = 0;

    std::shared_ptr<Photos> photos = std::make_shared<Photos>();
    std::set<PhotoAt> tex;
};
OwnState& os() {
    static OwnState s;
    return s;
}

void say(const std::string& t, bool bad = true) {
    os().said = t, os().said_bad = bad;
    os().said_until = ImGui::GetTime() + 6.0;
}

void tip(const char* t) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) || !ImGui::BeginTooltip()) return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 27.f);
    ImGui::TextUnformatted(t);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}
void text(const char* t, const ImVec4& c) {
    ImGui::PushStyleColor(ImGuiCol_Text, c);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(t);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}
void dim(const char* t) { text(t, theme::rgb(theme::muted)); }

bool field(const char* id, const char* hint, std::string& v) {
    char b[200];
    std::snprintf(b, sizeof(b), "%s", v.c_str());
    if (!ImGui::InputTextWithHint(id, hint, b, sizeof(b))) return false;
    v = b;
    return true;
}

// ---- the line ----

bool es() { return rg::says_y(os().line.cc); }
bool made_back() { return os().way == 1 && os().line.back == rg::OwnLine::kMade; }
bool fresh() { return os().drawn && os().drawn->no == os().no; } // what is shown is the line as it is
bool dirty() { return !os().line.empty() && !(os().line == os().saved); }

Drawing drawing() {
    const auto& l = os().line;
    return {{l.way[0], l.way[1]}, l.back};
}
void send() { os().no = os().job->set(os().line); }
void push(Drawing d) {
    auto& s = os();
    s.undo.push_back(std::move(d));
    if (s.undo.size() > 100) s.undo.erase(s.undo.begin());
    s.redo.clear();
}
template <class F> void change(F&& f) {
    Drawing d = drawing();
    f(os().line);
    if (d == drawing()) return;
    push(std::move(d));
    send();
}
void step_back(bool forward) {
    auto& s = os();
    auto &from = forward ? s.redo : s.undo, &to = forward ? s.undo : s.redo;
    if (from.empty() || s.drag != OwnState::kNone) return;
    to.push_back(drawing());
    const Drawing d = std::move(from.back());
    from.pop_back();
    for (int k = 0; k < 2; ++k) {
        const std::string hours = s.line.way[k].times;
        s.line.way[k] = d.way[k];
        s.line.way[k].times = hours;
    }
    s.line.back = d.back;
    send();
}

void fit() {
    auto& s = os();
    if (!s.town) return;
    V2d lo{1e18, 1e18}, hi{-1e18, -1e18};
    for (const auto& w : s.line.way)
        for (const auto& p : w.points) {
            const V2d q = s.town->fr.to_plane(p.first, p.second);
            lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
        }
    if (hi.x < lo.x) return;
    s.vx = (lo.x + hi.x) * 0.5, s.vy = (lo.y + hi.y) * 0.5;
    s.z = (std::clamp)(0.8 * (std::min)(s.canvas.x / (std::max)(400.0, hi.x - lo.x), s.canvas.y / (std::max)(400.0, hi.y - lo.y)), 0.003, 6.0);
}

void start_on(rg::OwnLine l, const fs::path& file) { // another line on the table
    auto& s = os();
    s.line = std::move(l);
    if (s.line.id.empty()) s.line.id = rg::new_own_id();
    s.saved = file.empty() ? rg::OwnLine{} : s.line;
    s.file = file;
    s.undo.clear(), s.redo.clear();
    s.drawn.reset(), s.town.reset();
    s.tool = s.way = 0, s.at_start = false, s.drag = OwnState::kNone, s.lit = -1;
    s.then = Then::None;
    for (const auto& w : s.line.way)
        if (!w.points.empty()) {
            s.job->open(w.points[0].first, w.points[0].second);
            s.town = s.job->map();
            fit();
            break;
        }
    send();
}

void go_to(double lat, double lon, double wide_m) {
    auto& s = os();
    if (!s.town || s.line.empty()) s.drawn.reset(), s.job->open(lat, lon), s.town = s.job->map(), send();
    const V2d p = s.town->fr.to_plane(lat, lon);
    s.vx = p.x, s.vy = p.y;
    s.z = (std::clamp)(s.canvas.x / (std::max)(500.0, wide_m), 0.003, 6.0);
}

void list_mine() {
    auto& s = os();
    s.mine.clear();
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(rg::own_lines_dir(omsi_root_for_merge()), ec)) {
        if (f.path().extension() != ".zip" || s.mine.size() >= 200) continue;
        rg::OwnLine l;
        std::string err;
        if (!rg::read_own(f.path(), l, err)) continue;
        std::string t = l.ref;
        if (!l.name.empty()) t += (t.empty() ? "" : "  ·  ") + l.name;
        if (t.empty()) t = path_utf8(f.path().stem());
        s.mine.push_back({f.path(), t + (l.place.empty() ? "" : "  (" + l.place + ")")});
    }
    std::sort(s.mine.begin(), s.mine.end(), [](const Mine& a, const Mine& b) { return a.label < b.label; });
}

fs::path free_file(const rg::OwnLine& l) {
    std::string n = l.ref + (l.name.empty() ? "" : " " + l.name);
    for (char& c : n)
        if (static_cast<unsigned char>(c) < 32 || std::strchr("<>:\"/\\|?*.", c)) c = ' ';
    const auto a = n.find_first_not_of(' ');
    n = a == std::string::npos ? std::string("sin numero") : n.substr(a, 80);
    while (!n.empty() && (static_cast<unsigned char>(n.back()) & 0xC0) == 0x80 && n.size() == 80) n.pop_back(); // (cut inside a letter)
    if (!n.empty() && static_cast<unsigned char>(n.back()) >= 0xC0) n.pop_back();
    while (!n.empty() && n.back() == ' ') n.pop_back();
    n = "Linea " + n;
    const fs::path dir = rg::own_lines_dir(omsi_root_for_merge());
    fs::path f = dir / (omsi::utf8_to_wide(n) + L".zip");
    std::error_code ec;
    for (int k = 2; fs::exists(f, ec) && k < 1000; ++k) f = dir / (omsi::utf8_to_wide(n) + L" (" + std::to_wstring(k) + L").zip");
    return f;
}

bool save() {
    auto& s = os();
    if (!fresh()) return false;
    const fs::path f = s.file.empty() ? free_file(s.line) : s.file;
    std::string err;
    if (!rg::write_own(f, s.line, *s.drawn, err)) return say(err), false;
    s.file = f, s.saved = s.line;
    list_mine();
    say(std::string(tr_lit("Guardada: ")) + path_utf8(f.filename()), false);
    return true;
}

// What it lacks to be made a map of ("" nothing).
std::string lacks() {
    const auto& s = os();
    const auto& l = s.line;
    if (!s.town) return tr_lit("Buscá primero la ciudad.");
    if (l.way[0].points.size() < 2) return tr_lit("Marcá en el mapa por dónde va: al menos el principio y el final.");
    if (l.back == rg::OwnLine::kDrawn && l.way[1].points.size() < 2) return tr_lit("Falta marcar por dónde vuelve.");
    if (l.ref.empty()) return tr_lit("Falta el número de la línea.");
    if (!fresh() || s.drawn->waiting) return {}; // (not known yet)
    for (int k = 0; k < (l.back == rg::OwnLine::kNone ? 1 : 2); ++k) {
        const auto& w = s.drawn->way[k];
        if (w.broken) return k ? tr_lit("En la vuelta hay un tramo en rojo: ahí no encontré calle. Mové ese punto o agregá otro en el medio.") : tr_lit("Hay un tramo en rojo: ahí no encontré calle. Mové ese punto o agregá otro en el medio.");
        if (std::count_if(w.stops.begin(), w.stops.end(), [](const auto& q) { return !q.off; }) < 2)
            return k ? tr_lit("Faltan paradas en la vuelta: al menos dos.") : tr_lit("Faltan paradas: al menos dos. Con el botón Paradas se marcan de a una o todas juntas.");
    }
    if (l.by_hours)
        for (int k = 0; k < (l.back == rg::OwnLine::kNone ? 1 : 2); ++k)
            if (rg::hours_of(l.way[k].times).empty()) return tr_lit("Falta escribir a qué hora sale.");
    return {};
}

void run_then() {
    auto& s = os();
    if (s.then == Then::None || !fresh() || (s.then == Then::Use && !s.job->settled())) return;
    const Then t = std::exchange(s.then, Then::None);
    if (t == Then::Export) {
        std::string err;
        if (rg::write_own(s.export_to, s.line, *s.drawn, err)) say(std::string(tr_lit("Exportada: ")) + path_utf8(s.export_to.filename()), false);
        else say(err);
        return;
    }
    if (t == Then::Use)
        if (const auto why = lacks(); !why.empty()) return say(why);
    if (!save()) {
        s.after = {};
        return;
    }
    if (t == Then::Use) {
        const auto v = rg::own_variants(s.file, s.line, *s.drawn);
        if (v.empty()) return say(tr_lit("Faltan paradas: al menos dos. Con el botón Paradas se marcan de a una o todas juntas."));
        s.open = false;
        if (s.use) s.use(v);
        return;
    }
    if (s.after) std::exchange(s.after, {})();
}

// Changes not kept: asked about before going on.
void leave(std::function<void()> f) {
    auto& s = os();
    if (!dirty()) return f();
    s.after = std::move(f);
    s.ask = true;
}

// ---- drawing ----

struct View {
    ImVec2 c;
    double x, y, z;
    [[nodiscard]] ImVec2 at(V2d p) const { return {c.x + static_cast<float>((p.x - x) * z), c.y - static_cast<float>((p.y - y) * z)}; }
    [[nodiscard]] V2d world(ImVec2 p) const { return {x + (p.x - c.x) / z, y - (p.y - c.y) / z}; }
};

void trace(const View& v, const std::vector<V2d>& p, std::vector<ImVec2>& out) { // (what is under a pixel and a half is skipped)
    out.clear();
    for (std::size_t i = 0; i < p.size(); ++i) {
        const ImVec2 s = v.at(p[i]);
        if (!out.empty() && i + 1 < p.size()) {
            const float dx = s.x - out.back().x, dy = s.y - out.back().y;
            if (dx * dx + dy * dy < 2.3f) continue;
        }
        out.push_back(s);
    }
}
void line_of(ImDrawList* dl, const std::vector<ImVec2>& p, ImU32 c, float th) {
    if (p.size() >= 2) dl->AddPolyline(p.data(), static_cast<int>(p.size()), c, 0, th);
}
void dashes(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c, float th) {
    const float dx = b.x - a.x, dy = b.y - a.y, l = std::sqrt(dx * dx + dy * dy);
    if (l < 1.f || l > 20000.f) return;
    for (float t = 0; t < l; t += 13.f) {
        const float e = (std::min)(l, t + 8.f);
        dl->AddLine(ImVec2(a.x + dx * t / l, a.y + dy * t / l), ImVec2(a.x + dx * e / l, a.y + dy * e / l), c, th);
    }
}
void arrow(ImDrawList* dl, ImVec2 at, ImVec2 d, float r, ImU32 c) { // d: a unit vector
    const ImVec2 n(-d.y, d.x);
    dl->AddTriangleFilled(ImVec2(at.x + d.x * r, at.y + d.y * r), ImVec2(at.x - d.x * r * 0.7f + n.x * r * 0.62f, at.y - d.y * r * 0.7f + n.y * r * 0.62f),
                          ImVec2(at.x - d.x * r * 0.7f - n.x * r * 0.62f, at.y - d.y * r * 0.7f - n.y * r * 0.62f), c);
}
void arrows(ImDrawList* dl, const std::vector<ImVec2>& p, float gap, float r, ImU32 c) {
    const ImVec2 lo = dl->GetClipRectMin(), hi = dl->GetClipRectMax();
    float t = gap * 0.5f;
    for (std::size_t i = 0; i + 1 < p.size(); ++i) {
        const float dx = p[i + 1].x - p[i].x, dy = p[i + 1].y - p[i].y, l = std::sqrt(dx * dx + dy * dy);
        if (l < 0.01f) continue;
        if ((std::max)(p[i].x, p[i + 1].x) < lo.x || (std::min)(p[i].x, p[i + 1].x) > hi.x || (std::max)(p[i].y, p[i + 1].y) < lo.y || (std::min)(p[i].y, p[i + 1].y) > hi.y) continue;
        for (; t < l; t += gap) arrow(dl, ImVec2(p[i].x + dx * t / l, p[i].y + dy * t / l), ImVec2(dx / l, dy / l), r, c);
        t -= l;
    }
}
void label(ImDrawList* dl, ImVec2 at, const char* t, ImU32 c) { // (readable on a photo)
    dl->AddText(ImVec2(at.x + 1.f, at.y + 1.f), col(0x000000, 0.9f), t);
    dl->AddText(at, c, t);
}

double lat_of(int z, int y) { return std::atan(std::sinh(kPi * (1.0 - 2.0 * y / static_cast<double>(1 << z)))) * 180.0 / kPi; }
double lon_of(int z, int x) { return x / static_cast<double>(1 << z) * 360.0 - 180.0; }

fs::path photo_path(const PhotoAt& t) {
    const auto [z, x, y] = t;
    return omsi_root_for_merge() / ".feditor" / "osm" / "preview" /
           ("m" + std::to_string(z) + "_" + std::to_string(x) + "_" + std::to_string(y) + "_" + std::to_string(static_cast<int>(os().photo)) + ".jpg");
}

int photo_state(const PhotoAt& t) { // 2: the file is there
    auto& s = os();
    const fs::path file = photo_path(t);
    std::lock_guard<std::mutex> lk(s.photos->mu);
    if (const auto it = s.photos->state.find(t); it != s.photos->state.end()) return it->second;
    std::error_code ec;
    if (fs::exists(file, ec)) return s.photos->state[t] = 2;
    if (s.photos->running >= 3) return 0;
    ++s.photos->running;
    s.photos->state[t] = 1;
    std::thread([ph = s.photos, t, file, from = s.photo] {
        std::error_code e;
        bool ok = false;
        try {
            fs::create_directories(file.parent_path(), e);
            const auto [z, x, y] = t;
            map::TileWgs84Bounds b;
            b.north = lat_of(z, y), b.south = lat_of(z, y + 1), b.west = lon_of(z, x), b.east = lon_of(z, x + 1);
            const double side = kRound / static_cast<double>(1 << z) * std::cos((b.north + b.south) * 0.5 * kPi / 180.0);
            fs::path part = file;
            part.replace_extension(".part.jpg");
            if (map::download_tile_aerial_satellite(from, b, static_cast<float>(side), 256, part, map::aerial_key_saved(from)).ok) {
                fs::rename(part, file, e);
                ok = !e;
            }
            fs::remove(part, e);
        } catch (...) {
        }
        std::lock_guard<std::mutex> lk2(ph->mu);
        ph->state[t] = ok ? 2 : 3;
        --ph->running;
    }).detach();
    return 1;
}

void draw_photo(ImDrawList* dl, const View& v, V2d lo, V2d hi) {
    auto& s = os();
    const auto& fr = s.town->fr;
    double s0 = 0, w0 = 0, n0 = 0, e0 = 0;
    fr.to_latlon(lo, s0, w0), fr.to_latlon(hi, n0, e0);
    const double span = hi.x - lo.x, deg = e0 - w0;
    if (deg <= 0 || span <= 0 || n0 > 84 || s0 < -84) return;
    const double px360 = 360.0 / deg * span * v.z; // the whole world, in pixels
    int fine = (std::min)(19, static_cast<int>(std::floor(std::log2(px360 / 180.0))));
    while (fine > 0 && (deg / 360.0 * std::exp2(fine) + 1) * (deg / 360.0 * std::exp2(fine) * (hi.y - lo.y) / span + 1) > 90) --fine; // (see texture_preview: 128 at a time)
    int waiting = 0;
    for (const int z : {fine - 2, fine}) { // (the coarse ones come at once and stay under the others)
        if (z < 8) continue;
        const double n = static_cast<double>(1 << z);
        const auto row = [&](double la) { return (1.0 - std::asinh(std::tan(la * kPi / 180.0)) / kPi) * 0.5 * n; };
        const int x0 = static_cast<int>(std::floor((w0 + 180) / 360 * n)), x1 = static_cast<int>(std::floor((e0 + 180) / 360 * n));
        const int y0 = static_cast<int>(std::floor(row(n0))), y1 = static_cast<int>(std::floor(row(s0)));
        if ((x1 - x0 + 1) * (y1 - y0 + 1) > 200) continue;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const PhotoAt t{z, x, y};
                if (photo_state(t) != 2) continue;
                if (!s.tex.count(t)) {
                    if (waiting >= 4 || s.tex.size() >= 1500) continue; // (each is decoded on a thread of its own, and kept on the disk)
                    s.tex.insert(t);
                }
                const auto q = texture_preview(photo_path(t), 256);
                if (q.w == 0 && !q.failed) ++waiting;
                if (!q.id) continue;
                dl->AddImage(static_cast<ImTextureID>(q.id), v.at(fr.to_plane(lat_of(z, y), lon_of(z, x))), v.at(fr.to_plane(lat_of(z, y + 1), lon_of(z, x + 1))), ImVec2(0, 0), ImVec2(1, 1),
                             IM_COL32(165, 165, 165, 255));
            }
    }
}

void draw_streets(ImDrawList* dl, const View& v, V2d lo, V2d hi) {
    const auto& m = *os().town;
    std::vector<ImVec2> buf;
    const int least = v.z > 0.12 ? 0 : v.z > 0.05 ? 1 : v.z > 0.015 ? 2 : 3;
    std::map<std::string, std::vector<ImVec2>> named;
    int names = 0;
    for (const auto& st : m.streets) {
        if (st.rank < least || st.hi.x < lo.x || st.lo.x > hi.x || st.hi.y < lo.y || st.lo.y > hi.y) continue;
        trace(v, st.pts, buf);
        const float th = st.rank == 3 ? 3.5f : st.rank == 2 ? 2.8f : st.rank == 1 ? 2.f : v.z > 0.5 ? 1.8f : 1.1f;
        line_of(dl, buf, col(st.rank == 3 ? 0x6FA8FF : st.rank == 2 ? theme::accent : 0xF2EADF, st.rank ? 0.8f : 0.6f), th);
        if (st.one && v.z > 0.45) {
            if (st.one < 0) std::reverse(buf.begin(), buf.end());
            arrows(dl, buf, 130.f, 4.5f, col(0xF2EADF, 0.8f));
        }
    }
    if (v.z < 0.35) return;
    for (auto st = m.streets.rbegin(); st != m.streets.rend() && names < 90; ++st) { // (the avenues' names first)
        if (st->name.empty() || (st->rank == 0 && v.z < 0.6) || st->hi.x < lo.x || st->lo.x > hi.x || st->hi.y < lo.y || st->lo.y > hi.y) continue;
        const V2d mid = st->pts[st->pts.size() / 2];
        const ImVec2 at = v.at((mid + st->pts[st->pts.size() / 2 - 1]) * 0.5), p0 = dl->GetClipRectMin(), p1 = dl->GetClipRectMax();
        if (at.x < p0.x || at.y < p0.y || at.x > p1.x || at.y > p1.y) continue;
        auto& had = named[st->name];
        if (std::any_of(had.begin(), had.end(), [&](ImVec2 q) { return std::hypot(q.x - at.x, q.y - at.y) < 420.f; })) continue;
        had.push_back(at), ++names;
        const ImVec2 ts = ImGui::CalcTextSize(st->name.c_str());
        label(dl, ImVec2(at.x - ts.x * 0.5f, at.y - ts.y * 0.5f), st->name.c_str(), col(0xFFFFFF, 0.9f));
    }
}

void draw_line(ImDrawList* dl, const View& v, int k, bool main) {
    const auto& s = os();
    if (!s.drawn) return;
    const auto& w = s.drawn->way[k];
    std::vector<ImVec2> buf;
    const std::uint32_t c = k ? kBack : kGo;
    for (const auto& l : w.legs) {
        if (l.ok) {
            trace(v, l.pts, buf);
            if (main) line_of(dl, buf, col(0x000000, 0.55f), 8.f);
            line_of(dl, buf, col(c, main ? 1.f : 0.55f), main ? 5.f : 3.f);
        } else if (l.pts.size() >= 2) {
            dashes(dl, v.at(l.pts.front()), v.at(l.pts.back()), col(s.drawn->waiting ? theme::muted : theme::danger), 3.f);
        }
    }
    trace(v, w.shape, buf);
    if (main) arrows(dl, buf, 95.f, 6.f, col(0x10202A));
}

struct Hit {
    int point = -1, stop = -1, leg = -1;
};
double px_dist(ImVec2 a, ImVec2 b) { return std::hypot(static_cast<double>(a.x) - b.x, static_cast<double>(a.y) - b.y); }

Hit pick(const View& v, ImVec2 m) {
    const auto& s = os();
    Hit h;
    if (made_back() || (s.way == 1 && s.line.back == rg::OwnLine::kNone)) return h;
    const auto& w = s.line.way[s.way];
    double best = 11;
    if (s.tool == 0) {
        for (std::size_t i = 0; i < w.points.size(); ++i)
            if (const double d = px_dist(v.at(s.town->fr.to_plane(w.points[i].first, w.points[i].second)), m); d <= best) best = d, h.point = static_cast<int>(i);
        if (h.point >= 0 || !fresh()) return h;
        best = 8;
        const V2d p = v.world(m);
        const auto& legs = s.drawn->way[s.way].legs;
        for (std::size_t i = 0; i < legs.size() && i + 1 < w.points.size(); ++i)
            for (std::size_t q = 0; q + 1 < legs[i].pts.size(); ++q)
                if (const double d = rg::seg_dist(p, legs[i].pts[q], legs[i].pts[q + 1]) * v.z; d < best) best = d, h.leg = static_cast<int>(i);
        return h;
    }
    for (std::size_t i = 0; i < w.stops.size(); ++i)
        if (const double d = px_dist(v.at(s.town->fr.to_plane(w.stops[i].lat, w.stops[i].lon)), m); d <= best) best = d, h.stop = static_cast<int>(i);
    return h;
}

std::pair<double, double> geo(V2d p) {
    double la = 0, lo = 0;
    os().town->fr.to_latlon(p, la, lo);
    return {la, lo};
}

void add_point(V2d p) {
    auto& s = os();
    const auto g = geo(p);
    const auto& pts = s.line.way[s.way].points;
    if (pts.size() >= 1000) return;
    if (!pts.empty()) {
        const auto& last = s.at_start ? pts.front() : pts.back();
        if (rg::len(s.town->fr.to_plane(last.first, last.second) - p) > 40000) return say(tr_lit("Ese punto está a más de 40 km del anterior: acercate o marcá uno en el medio."));
    }
    change([&](rg::OwnLine& l) {
        auto& q = l.way[s.way].points;
        q.insert(s.at_start ? q.begin() : q.end(), g);
    });
}

// A stop put or moved there: on the way, at its kerb, named after its corner. False: too far from the way.
bool place_stop(rg::OwnStop& o, V2d p) {
    auto& s = os();
    if (!fresh()) return false;
    rg::OwnDrawn::Stop at;
    double away = 0;
    if (!rg::put_on_way(s.drawn->way[s.way].shape, p, s.drawn->left, 0, at, away) || away > (std::clamp)(18.0 / s.z, 25.0, 60.0)) return false;
    std::tie(o.lat, o.lon) = geo(at.pole);
    if (!o.named) o.name = rg::corner_name(*s.town, at.on, es());
    return true;
}

void draw_canvas(ImVec2 size) {
    auto& s = os();
    size.x = (std::max)(size.x, 100.f), size.y = (std::max)(size.y, 100.f);
    s.canvas = size;
    const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + size.x, p0.y + size.y);
    ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive(), pressed = ImGui::IsItemActivated();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, col(theme::mantle), 8.f);
    if (!s.town) {
        const char* t = tr_lit("Escribí tu ciudad a la izquierda y tocá Buscar.");
        const ImVec2 ts = ImGui::CalcTextSize(t);
        dl->AddText(ImVec2((p0.x + p1.x - ts.x) * 0.5f, (p0.y + p1.y - ts.y) * 0.5f), col(theme::muted), t);
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    View v{ImVec2((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f), s.vx, s.vy, s.z};
    if (hov && io.MouseWheel != 0.f) {
        const V2d m = v.world(io.MousePos);
        s.z = (std::clamp)(s.z * std::pow(1.22, static_cast<double>(io.MouseWheel)), 0.003, 6.0);
        s.vx = m.x - (io.MousePos.x - v.c.x) / s.z;
        s.vy = m.y + (io.MousePos.y - v.c.y) / s.z;
        v = View{v.c, s.vx, s.vy, s.z};
    }
    const Hit h = hov && !act ? pick(v, io.MousePos) : pressed ? pick(v, io.MousePos) : Hit{};
    if (pressed) {
        s.press = io.MousePos;
        s.before = drawing();
        s.drag = OwnState::kPan, s.grab = -1;
        if (ImGui::IsMouseDown(0)) {
            if (h.point >= 0) s.drag = OwnState::kPoint, s.grab = h.point;
            else if (h.stop >= 0) s.drag = OwnState::kStop, s.grab = h.stop;
            else if (h.leg >= 0 && !io.KeyCtrl) s.drag = OwnState::kLeg, s.grab = h.leg;
        }
    }
    const float mx = io.MousePos.x - s.press.x, my = io.MousePos.y - s.press.y;
    bool dragged = false; // a click is a press that hardly moved
    for (const int b : {0, 1, 2}) dragged |= io.MouseDragMaxDistanceSqr[b] > 25.f && (ImGui::IsMouseDown(b) || ImGui::IsMouseReleased(b));
    const V2d m = v.world(io.MousePos);
    auto& w = s.line.way[s.way];
    if (act && dragged) {
        if (s.drag == OwnState::kLeg) { // (a new point, already in the hand)
            w.points.insert(w.points.begin() + s.grab + 1, geo(m));
            s.drag = OwnState::kPoint, ++s.grab;
        }
        if (s.drag == OwnState::kPoint && s.grab < static_cast<int>(w.points.size())) w.points[static_cast<std::size_t>(s.grab)] = geo(m);
        else if (s.drag == OwnState::kStop && s.grab < static_cast<int>(w.stops.size())) std::tie(w.stops[static_cast<std::size_t>(s.grab)].lat, w.stops[static_cast<std::size_t>(s.grab)].lon) = geo(m);
        else if (s.drag == OwnState::kPan) s.vx -= io.MouseDelta.x / s.z, s.vy += io.MouseDelta.y / s.z;
        v = View{v.c, s.vx, s.vy, s.z};
    }
    if (s.drag != OwnState::kNone && !act) { // let go
        const auto what = std::exchange(s.drag, OwnState::kNone);
        const bool click = hov && !dragged && mx * mx + my * my < 26.f, left = ImGui::IsMouseReleased(0), right = ImGui::IsMouseReleased(1);
        if (dragged) {
            if (what == OwnState::kStop && s.grab < static_cast<int>(w.stops.size()) && !place_stop(w.stops[static_cast<std::size_t>(s.grab)], m)) {
                for (int k = 0; k < 2; ++k) s.line.way[k] = s.before.way[k];
                say(tr_lit("La parada tiene que quedar sobre el recorrido."));
            } else if ((what == OwnState::kPoint || what == OwnState::kStop) && !(s.before == drawing())) {
                push(std::move(s.before));
                send();
            }
        } else if (click && right) {
            const Hit g = pick(v, io.MousePos);
            if (g.point >= 0) change([&](rg::OwnLine& l) { l.way[s.way].points.erase(l.way[s.way].points.begin() + g.point); });
            if (g.stop >= 0) change([&](rg::OwnLine& l) { l.way[s.way].stops.erase(l.way[s.way].stops.begin() + g.stop); });
        } else if (click && left) {
            if (s.way == 1 && s.line.back == rg::OwnLine::kMade) say(tr_lit("La vuelta se arma sola. Para cambiarla, elegí «La marco yo» a la izquierda."));
            else if (s.way == 1 && s.line.back == rg::OwnLine::kNone) say(tr_lit("Esta línea no tiene vuelta. Se cambia a la izquierda."));
            else if (s.tool == 0) {
                if (what == OwnState::kPan) add_point(m);
                else if (what == OwnState::kLeg) change([&](rg::OwnLine& l) { l.way[s.way].points.insert(l.way[s.way].points.begin() + s.grab + 1, geo(m)); });
            } else if (what == OwnState::kPan) {
                rg::OwnStop o;
                if (w.points.size() < 2) say(tr_lit("Primero marcá el recorrido: las paradas van encima."));
                else if (!fresh()) say(tr_lit("Esperá un segundo: estoy armando el recorrido."));
                else if (!place_stop(o, m)) say(tr_lit("Tocá más cerca del recorrido."));
                else change([&](rg::OwnLine& l) { l.way[s.way].stops.push_back(o); });
            }
        }
    }
    const V2d lo = v.world(ImVec2(p0.x, p1.y)), hi = v.world(ImVec2(p1.x, p0.y));
    const auto south = geo(lo), north = geo(hi);
    const bool close = s.job->look(south.first, south.second, north.first, north.second);

    dl->PushClipRect(p0, p1, true);
    draw_photo(dl, v, lo, hi);
    draw_streets(dl, v, lo, hi);
    if (s.line.back != rg::OwnLine::kNone) draw_line(dl, v, 1 - s.way, false);
    draw_line(dl, v, s.way, true);
    const auto& fr = s.town->fr;
    if (s.tool == 1 && v.z > 0.25)
        for (const auto& [p, name] : s.town->poles)
            if (p.x > lo.x && p.x < hi.x && p.y > lo.y && p.y < hi.y) dl->AddCircle(v.at(p), 4.f, col(theme::info, 0.9f), 0, 1.5f);
    const auto mark = [&](ImVec2 at, const std::string& name, bool lit, bool bad) {
        const float r = lit ? 8.f : 6.f;
        dl->AddRectFilled(ImVec2(at.x - r, at.y - r), ImVec2(at.x + r, at.y + r), col(0xFFFFFF), 2.f);
        dl->AddRect(ImVec2(at.x - r, at.y - r), ImVec2(at.x + r, at.y + r), col(bad ? theme::danger : lit ? theme::accent : 0x10202A), 2.f, 0, 2.f);
        if ((v.z > 0.5 || lit) && !name.empty()) label(dl, ImVec2(at.x + r + 4.f, at.y - ImGui::GetTextLineHeight() * 0.5f), name.c_str(), col(0xFFFFFF));
    };
    if (made_back()) {
        if (s.drawn)
            for (std::size_t i = 0; i < s.drawn->way[1].stops.size(); ++i) mark(v.at(s.drawn->way[1].stops[i].pole), s.drawn->way[1].stops[i].name, s.lit == static_cast<int>(i), false);
    } else if (s.way == 0 || s.line.back == rg::OwnLine::kDrawn) {
        std::set<int> far_;
        if (fresh())
            for (const auto& o : s.drawn->way[s.way].stops)
                if (o.off) far_.insert(o.from);
        for (std::size_t i = 0; i < w.stops.size(); ++i) {
            const int n = static_cast<int>(i);
            mark(v.at(fr.to_plane(w.stops[i].lat, w.stops[i].lon)), w.stops[i].name, s.lit == n || h.stop == n || (s.drag == OwnState::kStop && s.grab == n), far_.count(n) > 0);
        }
        for (std::size_t i = 0; i < w.points.size(); ++i) {
            const ImVec2 at = v.at(fr.to_plane(w.points[i].first, w.points[i].second));
            const bool end = i == 0 || i + 1 == w.points.size(), held = s.drag == OwnState::kPoint && s.grab == static_cast<int>(i);
            const float r = held || h.point == static_cast<int>(i) ? 8.f : end ? 7.f : 5.f;
            if (s.tool == 1 && !end) continue;
            if (held) {
                if (i > 0) dashes(dl, v.at(fr.to_plane(w.points[i - 1].first, w.points[i - 1].second)), at, col(0xFFFFFF, 0.8f), 2.f);
                if (i + 1 < w.points.size()) dashes(dl, at, v.at(fr.to_plane(w.points[i + 1].first, w.points[i + 1].second)), col(0xFFFFFF, 0.8f), 2.f);
            }
            dl->AddCircleFilled(at, r, col(i == 0 ? theme::success : i + 1 == w.points.size() ? theme::danger : 0xFFFFFF));
            dl->AddCircle(at, r, col(0x10202A), 0, 2.f);
        }
        if (h.leg >= 0 && !act) dl->AddCircle(io.MousePos, 6.f, col(0xFFFFFF), 0, 2.f);
    }
    const std::string by = map_credit(s.photo);
    const ImVec2 ts = ImGui::CalcTextSize(by.c_str());
    label(dl, ImVec2(p1.x - ts.x - 8.f, p1.y - ts.y - 6.f), by.c_str(), col(0xFFFFFF, 0.8f));
    if (!close) label(dl, ImVec2(p0.x + 10.f, p0.y + 8.f), tr_lit("Acercate con la rueda del mouse para ver las calles."), col(0xFFFFFF));
    else if (s.job->fetching()) label(dl, ImVec2(p0.x + 10.f, p0.y + 8.f), tr_lit("Bajando las calles de OpenStreetMap..."), col(0xFFFFFF));
    dl->PopClipRect();
    if (hov && h.stop >= 0 && h.stop < static_cast<int>(w.stops.size()) && !act && !w.stops[static_cast<std::size_t>(h.stop)].name.empty()) ImGui::SetTooltip("%s", w.stops[static_cast<std::size_t>(h.stop)].name.c_str());
}

// ---- the left side ----

void draw_where() {
    auto& s = os();
    ImGui::SeparatorText(tr_lit("Dónde"));
    const char* go = tr_lit("Buscar");
    const float bw = ImGui::CalcTextSize(go).x + ImGui::GetStyle().FramePadding.x * 2.f + 8.f;
    ImGui::SetNextItemWidth(-bw - ImGui::GetStyle().ItemSpacing.x);
    const bool enter = ImGui::InputTextWithHint("##city", tr_lit("Ciudad, o coordenadas"), s.city, sizeof(s.city), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool can = s.city[0] && !s.looking.valid();
    ImGui::BeginDisabled(!can);
    if (ImGui::Button(go, ImVec2(bw, 0.f)) || (enter && can)) {
        s.hits.clear(), s.city_said.clear();
        double la = 0, lo = 0;
        char rest = 0;
        if (std::sscanf(s.city, " %lf , %lf %c", &la, &lo, &rest) == 2 && std::fabs(la) < 84 && std::fabs(lo) <= 180) {
            if (s.line.cc.empty()) s.line.cc = s.home;
            go_to(la, lo, 1800);
            send();
        } else {
            s.looking = std::async(std::launch::async, [q = std::string(s.city), cc = s.home] {
                Cities c;
                if (!cc.empty()) c.v = rg::find_cities(q, c.error, cc);
                if (c.v.empty()) c.v = rg::find_cities(q, c.error); // (not in that country: anywhere)
                return c;
            });
        }
    }
    ImGui::EndDisabled();
    const auto take = [&](const rg::CityHit& c) {
        if (s.line.empty() || s.line.cc.empty()) s.line.cc = c.cc, s.line.place = c.name; // (before: it says the side one drives on)
        go_to(c.lat, c.lon, (std::clamp)((c.e - c.w) * 111195.0 * std::cos(c.lat * kPi / 180.0), 2000.0, 4500.0));
        send();
        s.hits.clear();
    };
    if (s.looking.valid()) {
        dim(tr_lit("Buscando..."));
        if (s.looking.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            auto c = s.looking.get();
            s.city_said = c.error;
            s.hits = std::move(c.v);
            if (s.hits.size() == 1) take(rg::CityHit(s.hits[0]));
        }
    }
    if (!s.city_said.empty()) text(s.city_said.c_str(), theme::rgb(theme::warning));
    for (std::size_t i = 0; i < s.hits.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const bool hit = ImGui::Selectable(s.hits[i].name.c_str());
        ImGui::PopID();
        if (hit) {
            take(rg::CityHit(s.hits[i])); // (a copy: it empties the list)
            break;
        }
    }
}

void draw_mine() {
    auto& s = os();
    ImGui::SeparatorText(tr_lit("Mis líneas"));
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::BeginCombo("##mine", s.file.empty() ? tr_lit("Línea nueva") : path_utf8(s.file.stem()).c_str())) {
        if (ImGui::Selectable(tr_lit("Línea nueva"), s.file.empty())) leave([] { start_on({}, {}); });
        for (std::size_t i = 0; i < s.mine.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(s.mine[i].label.c_str(), s.mine[i].file == s.file)) {
                const fs::path f = s.mine[i].file;
                leave([f] {
                    rg::OwnLine l;
                    std::string err;
                    if (rg::read_own(f, l, err)) start_on(std::move(l), f);
                    else say(err);
                });
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::Button(tr_lit("Importar..."))) {
        wchar_t name[MAX_PATH]{};
        OPENFILENAMEW o{};
        o.lStructSize = sizeof(o);
        o.hwndOwner = GetActiveWindow();
        o.lpstrFilter = L"Feditor (*.zip)\0*.zip\0";
        o.lpstrFile = name;
        o.nMaxFile = MAX_PATH;
        o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&o)) {
            const fs::path f = name;
            leave([f] {
                rg::OwnLine l;
                std::string err;
                if (!rg::read_own(f, l, err)) return say(err);
                start_on(std::move(l), {});
                say(tr_lit("Importada. Tocá Guardar para dejarla entre tus líneas."), false);
            });
        }
    }
    tip(tr_lit("Abre una línea que te pasó otra persona: el archivo que se hace con Exportar."));
    ImGui::SameLine();
    ImGui::BeginDisabled(s.line.way[0].points.size() < 2);
    if (ImGui::Button(tr_lit("Exportar..."))) {
        wchar_t name[MAX_PATH]{};
        const std::wstring had = (s.file.empty() ? free_file(s.line) : s.file).filename().wstring();
        had.copy(name, MAX_PATH - 1);
        OPENFILENAMEW o{};
        o.lStructSize = sizeof(o);
        o.hwndOwner = GetActiveWindow();
        o.lpstrFilter = L"Feditor (*.zip)\0*.zip\0";
        o.lpstrFile = name;
        o.nMaxFile = MAX_PATH;
        o.lpstrDefExt = L"zip";
        o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetSaveFileNameW(&o)) s.export_to = name, s.then = Then::Export;
    }
    ImGui::EndDisabled();
    tip(tr_lit("Guarda la línea en un archivo para pasársela a alguien. No se sube nada a internet."));
    if (!s.file.empty()) {
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Borrar..."))) s.to_delete = s.file;
    }
}

void draw_service() {
    auto& s = os();
    auto& l = s.line;
    if (!ImGui::CollapsingHeader(tr_lit("Horarios"), ImGuiTreeNodeFlags_DefaultOpen)) return;
    if (ImGui::RadioButton(tr_lit("Cada tantos minutos"), !l.by_hours)) l.by_hours = false;
    if (ImGui::RadioButton(tr_lit("A estas horas"), l.by_hours)) l.by_hours = true;
    if (l.by_hours) {
        const int k = l.back == rg::OwnLine::kNone ? 0 : s.way;
        dim(k ? tr_lit("Salidas de la vuelta, todos los días. Por ejemplo: 6:10 6:40 7:15") : tr_lit("Salidas de la ida, todos los días. Por ejemplo: 6:10 6:40 7:15"));
        static char b[8000];
        std::snprintf(b, sizeof(b), "%s", l.way[k].times.c_str());
        ImGui::PushID(k); // (each way its own box)
        if (ImGui::InputTextMultiline("##times", b, sizeof(b), ImVec2(-1.f, ImGui::GetTextLineHeight() * 4.f))) l.way[k].times = b;
        ImGui::PopID();
        std::string bad;
        const auto v = rg::hours_of(l.way[k].times, &bad);
        char t[200];
        std::snprintf(t, sizeof(t), tr_lit("%d salidas"), static_cast<int>(v.size()));
        dim(t);
        if (!bad.empty()) std::snprintf(t, sizeof(t), tr_lit("No entiendo «%.40s»: van así, 6:40"), bad.c_str()), text(t, theme::rgb(theme::warning));
    } else {
        const char* const days[3] = {tr_lit("Lunes a viernes"), tr_lit("Sábados"), tr_lit("Domingos")};
        float x = 0;
        for (const char* d : days) x = (std::max)(x, ImGui::CalcTextSize(d).x);
        for (int i = 0; i < 3; ++i) {
            ImGui::PushID(i);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(days[i]);
            ImGui::SameLine(x + 14.f);
            ImGui::SetNextItemWidth(-1.f);
            ImGui::SliderInt("##every", &l.every[i], 0, 120, l.every[i] ? tr_lit("cada %d min") : tr_lit("no hay servicio"), ImGuiSliderFlags_AlwaysClamp);
            ImGui::PopID();
        }
        ImGui::SetNextItemWidth(-1.f);
        ImGui::DragIntRange2("##hours", &l.first, &l.last, 0.1f, 0, 28, "%d h", "%d h", ImGuiSliderFlags_AlwaysClamp);
        tip(tr_lit("La hora del primer bus y la del último. Después de medianoche seguí contando: 25 es la una."));
    }
    ImGui::SetNextItemWidth(-1.f);
    ImGui::SliderInt("##speed", &l.speed, 8, 70, tr_lit("%d km/h de promedio"), ImGuiSliderFlags_AlwaysClamp);
    tip(tr_lit("Con las paradas incluidas: de acá sale a qué hora pasa por cada una. En una ciudad suele ser entre 12 y 20."));
}

void draw_stops() {
    auto& s = os();
    auto& l = s.line;
    s.lit = -1;
    if (s.way == 1 && l.back == rg::OwnLine::kNone) return;
    const bool made = made_back();
    char t[160];
    const std::size_t n = made ? (s.drawn ? s.drawn->way[1].stops.size() : 0) : l.way[s.way].stops.size();
    std::snprintf(t, sizeof(t), tr_lit("Paradas (%d)"), static_cast<int>(n));
    ImGui::SeparatorText(t);
    if (made) {
        dim(tr_lit("Son las de la ida, puestas de este lado."));
        for (std::size_t i = 0; i < n; ++i) {
            const auto& o = s.drawn->way[1].stops[i];
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable((std::to_string(i + 1) + ". " + (o.name.empty() ? std::string("-") : o.name)).c_str())) s.vx = o.on.x, s.vy = o.on.y, s.z = (std::max)(s.z, 0.8);
            if (ImGui::IsItemHovered()) s.lit = static_cast<int>(i);
            ImGui::PopID();
        }
        return;
    }
    const bool can = fresh() && s.drawn->way[s.way].shape.size() >= 2 && !s.drawn->waiting;
    ImGui::BeginDisabled(!can);
    const auto put = [&](std::vector<rg::OwnStop> v, const char* none) {
        if (v.empty()) return say(none);
        change([&](rg::OwnLine& o) { o.way[s.way].stops = std::move(v); });
    };
    if (ImGui::Button(tr_lit("Poner solas"))) put(rg::stops_every(s.drawn->way[s.way], *s.town, s.drawn->left, es(), s.every), tr_lit("El recorrido es muy corto."));
    ImGui::EndDisabled();
    tip(tr_lit("Reemplaza las paradas por una cada tantos metros, con el nombre de su esquina. Se puede deshacer."));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.f);
    ImGui::SliderInt("##gap", &s.every, 100, 1500, tr_lit("cada %d m"), ImGuiSliderFlags_AlwaysClamp);
    ImGui::BeginDisabled(!can);
    if (ImGui::Button(tr_lit("Usar las de OpenStreetMap"), ImVec2(-1.f, 0.f))) put(rg::stops_known(s.drawn->way[s.way], *s.town, s.drawn->left, es()), tr_lit("OpenStreetMap no tiene paradas sobre este recorrido."));
    ImGui::EndDisabled();
    tip(tr_lit("Reemplaza las paradas por las que figuran en OpenStreetMap sobre este recorrido. Pueden ser de otras líneas: revisalas. Se puede deshacer."));
    std::vector<int> order; // (as the line passes by them)
    if (fresh()) {
        for (const auto& o : s.drawn->way[s.way].stops)
            if (o.from >= 0 && o.from < static_cast<int>(n)) order.push_back(o.from);
    } else
        for (std::size_t i = 0; i < n; ++i) order.push_back(static_cast<int>(i));
    int gone = -1;
    bool renamed = false;
    for (std::size_t q = 0; q < order.size(); ++q) {
        const int i = order[q];
        auto& o = l.way[s.way].stops[static_cast<std::size_t>(i)];
        ImGui::PushID(i);
        std::snprintf(t, sizeof(t), "%d", static_cast<int>(q) + 1);
        if (ImGui::Button(t, ImVec2(ImGui::GetFontSize() * 2.2f, 0.f))) {
            const V2d p = s.town->fr.to_plane(o.lat, o.lon);
            s.vx = p.x, s.vy = p.y, s.z = (std::max)(s.z, 0.8);
        }
        tip(tr_lit("Llevar el mapa a esta parada."));
        bool over = ImGui::IsItemHovered();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
        const Drawing was = drawing();
        if (field("##name", tr_lit("Nombre de la parada"), o.name)) o.named = !o.name.empty();
        over |= ImGui::IsItemHovered();
        if (ImGui::IsItemActivated()) s.unnamed = was;
        renamed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        if (ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0.f))) gone = i;
        tip(tr_lit("Sacar esta parada."));
        if (over) s.lit = i;
        ImGui::PopID();
    }
    if (renamed) push(s.unnamed), send();
    if (gone >= 0) change([&](rg::OwnLine& o) { o.way[s.way].stops.erase(o.way[s.way].stops.begin() + gone); });
}

void set_back(int how) {
    auto& s = os();
    if (how == s.line.back) return;
    if (how == rg::OwnLine::kDrawn && s.line.way[1].points.empty() && !(fresh() && !s.drawn->waiting) && s.line.way[0].points.size() >= 2)
        return say(tr_lit("Esperá un segundo: estoy armando el recorrido."));
    change([&](rg::OwnLine& l) {
        if (how == rg::OwnLine::kDrawn && l.way[1].points.empty() && s.drawn) { // (begun with the one it made)
            const auto& w = s.drawn->way[1];
            for (std::size_t i = 0; i < w.legs.size(); ++i) {
                if (i == 0) l.way[1].points.push_back(geo(w.legs[i].pts.front()));
                l.way[1].points.push_back(geo(w.legs[i].pts.back()));
            }
            for (const auto& o : w.stops) {
                const auto g = geo(o.pole);
                l.way[1].stops.push_back({g.first, g.second, o.name, false});
            }
        }
        l.back = how;
    });
    s.way = how == rg::OwnLine::kDrawn ? 1 : how == rg::OwnLine::kNone ? 0 : s.way;
}

void draw_left() {
    auto& s = os();
    auto& l = s.line;
    if (ImFont* tf = ui_font_title()) ImGui::PushFont(tf);
    ImGui::TextColored(theme::rgb(theme::accent), "%s", tr_lit("Armá tu línea"));
    if (ui_font_title()) ImGui::PopFont();
    text(tr_lit("No es un recorrido oficial: sale de lo que marques vos sobre las calles de OpenStreetMap. Si la empresa publica el suyo (GTFS), usá ese."), theme::rgb(theme::warning));
    draw_mine();
    draw_where();
    ImGui::SeparatorText(tr_lit("La línea"));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.3f);
    field("##ref", tr_lit("Número"), l.ref);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.f);
    field("##name", tr_lit("Nombre: Centro - Estación"), l.name);
    ImGui::SetNextItemWidth(-1.f);
    field("##op", tr_lit("Empresa (opcional)"), l.op);
    ImGui::SeparatorText(tr_lit("La vuelta"));
    if (ImGui::RadioButton(tr_lit("Se arma sola con la ida"), l.back == rg::OwnLine::kMade)) set_back(rg::OwnLine::kMade);
    tip(tr_lit("Vuelve por las mismas calles, o por la de al lado donde son de mano única."));
    if (ImGui::RadioButton(tr_lit("La marco yo"), l.back == rg::OwnLine::kDrawn)) set_back(rg::OwnLine::kDrawn);
    tip(tr_lit("Empieza con la que se armó sola, para corregirla."));
    if (ImGui::RadioButton(tr_lit("No tiene: termina donde empieza"), l.back == rg::OwnLine::kNone)) set_back(rg::OwnLine::kNone);
    ImGui::Spacing();
    draw_service();
    draw_stops();
}

void draw_tools(float w) {
    auto& s = os();
    float x = 0;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const auto button = [&](const char* t, bool lit, bool enabled = true) { // (on the next line when it does not fit)
        const float bw = ImGui::CalcTextSize(t).x + ImGui::GetStyle().FramePadding.x * 2;
        if (x > 0 && x + bw <= w) ImGui::SameLine();
        else x = 0;
        x += bw + gap;
        if (lit) {
            ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent, 0.9f));
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::crust));
        }
        ImGui::BeginDisabled(!enabled);
        const bool r = ImGui::Button(t);
        ImGui::EndDisabled();
        if (lit) ImGui::PopStyleColor(2);
        return r;
    };
    ImGui::BeginDisabled(s.drag != OwnState::kNone);
    if (button((std::string(tr_lit("Ida")) + "###there").c_str(), s.way == 0)) s.way = 0;
    if (button((std::string(tr_lit("Vuelta")) + "###back").c_str(), s.way == 1, s.line.back != rg::OwnLine::kNone)) s.way = 1;
    if (button((std::string(tr_lit("Recorrido")) + "###t0").c_str(), s.tool == 0)) s.tool = 0;
    tip(tr_lit("Clic: agrega un punto por donde pasa. Arrastrar un punto lo mueve; arrastrar la línea la desvía. Clic derecho: lo borra. Ctrl + clic: agrega al final aunque toques la línea."));
    if (button((std::string(tr_lit("Paradas")) + "###t1").c_str(), s.tool == 1)) s.tool = 1;
    tip(tr_lit("Clic sobre el recorrido: agrega una parada con el nombre de la esquina. Se arrastran y se borran con clic derecho. Los círculos son las que figuran en OpenStreetMap."));
    if (button(tr_lit("Deshacer"), false, !s.undo.empty())) step_back(false);
    if (button(tr_lit("Rehacer"), false, !s.redo.empty())) step_back(true);
    if (button(tr_lit("Ver todo"), false, !s.line.empty())) fit();
    if (s.tool == 0 && button(tr_lit("Agregar al principio"), s.at_start)) s.at_start = !s.at_start;
    if (s.tool == 0) tip(tr_lit("Prendido, los puntos nuevos van antes del primero (el verde) en vez de después del último (el rojo)."));
    ImGui::EndDisabled();
}

void draw_bottom(float w) {
    auto& s = os();
    const float h = ImGui::GetFrameHeight() * 1.3f, pad = ImGui::GetStyle().FramePadding.x * 2 + 18.f, gap = ImGui::GetStyle().ItemSpacing.x;
    const char *back = tr_lit("Volver"), *keep = tr_lit("Guardar"), *go = tr_lit("Usar en el mapa");
    const float wb = ImGui::CalcTextSize(back).x + pad, wk = ImGui::CalcTextSize(keep).x + pad, wg = ImGui::CalcTextSize(go).x + pad;
    const float x0 = ImGui::GetCursorPosX(), y0 = ImGui::GetCursorPosY(), room = (std::max)(80.f, w - wb - wk - wg - gap * 4);
    const std::string need = lacks(), err = s.job->error();
    std::string a;
    std::uint32_t c = theme::text;
    char t[200];
    if (ImGui::GetTime() < s.said_until) a = s.said, c = s.said_bad ? theme::warning : theme::success;
    else if (!err.empty()) a = err, c = theme::danger;
    else if (!need.empty()) a = need, c = theme::warning;
    else if (!s.job->settled() || s.then != Then::None) a = tr_lit("Armando el recorrido...");
    else if (s.line.back == rg::OwnLine::kNone) std::snprintf(t, sizeof(t), tr_lit("%.1f km"), s.drawn->way[0].metres / 1000), a = t;
    else std::snprintf(t, sizeof(t), tr_lit("Ida %.1f km · vuelta %.1f km"), s.drawn->way[0].metres / 1000, s.drawn->way[1].metres / 1000), a = t;
    float used = 0;
    if (!err.empty()) {
        if (ImGui::Button(tr_lit("Reintentar"))) s.job->retry();
        used = ImGui::GetItemRectSize().x + gap;
        ImGui::SameLine();
    }
    ImGui::PushTextWrapPos(x0 + room);
    if (room > used) ImGui::TextColored(theme::rgb(c), "%s", a.c_str());
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPos(ImVec2(x0 + w - wb - wk - wg - gap * 2, y0));
    if (ImGui::Button(back, ImVec2(wb, h))) leave([] { os().open = false; });
    ImGui::SameLine();
    ImGui::BeginDisabled(!dirty() || s.line.way[0].points.size() < 2);
    if (ImGui::Button(keep, ImVec2(wk, h))) s.after = {}, s.then = Then::Save;
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!need.empty());
    ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent, need.empty() ? 0.95f : 0.35f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(theme::accent_hi));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::rgb(theme::accent_lo));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(need.empty() ? theme::crust : theme::muted));
    if (ImGui::Button(go, ImVec2(wg, h))) s.after = {}, s.then = Then::Use;
    ImGui::PopStyleColor(4);
    ImGui::EndDisabled();
    tip(need.empty() ? tr_lit("Guarda la línea y la suma a los recorridos del mapa. Después se elige qué generar, como con cualquier otra.") : need.c_str());
}

void draw_questions() {
    auto& s = os();
    if (std::exchange(s.ask, false)) ImGui::OpenPopup("##keep");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("##keep", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr_lit("La línea tiene cambios sin guardar."));
        ImGui::Spacing();
        ImGui::BeginDisabled(s.line.way[0].points.size() < 2);
        if (ImGui::Button(tr_lit("Guardar"))) s.then = Then::Save, ImGui::CloseCurrentPopup(); // (then goes on: see run_then)
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("No guardar"))) {
            ImGui::CloseCurrentPopup();
            if (s.after) std::exchange(s.after, {})();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Seguir editando"))) s.after = {}, ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (!s.to_delete.empty() && !ImGui::IsPopupOpen("##delete")) ImGui::OpenPopup("##delete");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("##delete", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text(tr_lit("¿Borrar «%s»? No se puede deshacer."), path_utf8(s.to_delete.stem()).c_str());
        ImGui::Spacing();
        if (ImGui::Button(tr_lit("Borrar"))) {
            std::error_code ec;
            const bool ok = fs::remove(s.to_delete, ec);
            s.to_delete.clear();
            ImGui::CloseCurrentPopup();
            if (ok) start_on({}, {}), list_mine();
            else say(tr_lit("No se pudo borrar el archivo."));
        }
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cancelar"))) s.to_delete.clear(), ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

} // namespace

bool own_line_is_open() { return os().open; }

void open_own_line(const std::string& cc, const std::string& ref, map::SatelliteProvider photo, std::function<void(const std::vector<rg::LineVariant>&)> use) {
    auto& s = os();
    rg::keep_answers_in(omsi_root_for_merge() / ".feditor" / "osm" / "busquedas");
    if (!s.job) s.job = std::make_unique<rg::OwnLineJob>();
    s.use = std::move(use);
    s.home = cc;
    if (const auto p = map::aerial_or_default(photo); p != s.photo) s.photo = p, s.photos = std::make_shared<Photos>(), s.tex.clear();
    s.open = s.focus = true;
    list_mine();
    if (s.line.id.empty() || (!dirty() && !ref.empty() && s.line.ref != ref)) start_on({}, {}); // (else the one that was there, as it was left)
    if (s.line.empty() && s.line.ref.empty()) s.line.ref = ref;
}

void draw_own_line() {
    auto& s = os();
    if (!s.open) return;
    if (auto m = s.job->map(); m && s.town) s.town = std::move(m); // (none until there is a place)
    if (auto d = s.job->drawn(); d && s.town) s.drawn = std::move(d);
    run_then();
    if (!s.open) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    if (s.focus) ImGui::SetNextWindowFocus(), s.focus = false;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::rgb(theme::crust, 1.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f, 10.f));
    if (ImGui::Begin("##feditor_own_line", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        const ImGuiIO& io = ImGui::GetIO();
        if (!io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z)) step_back(io.KeyShift);
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y)) step_back(true);
        }
        const ImVec2 all = ImGui::GetContentRegionAvail();
        const float gap = 10.f, foot = (std::max)(ImGui::GetFrameHeight() * 1.3f, ImGui::GetTextLineHeightWithSpacing() * 2.f) + 6.f;
        const float left = (std::clamp)(ImGui::GetFontSize() * 22.f, 330.f, (std::max)(331.f, all.x * 0.34f)), high = all.y - foot - gap;
        ImGui::BeginChild("##left", ImVec2(left, high));
        draw_left();
        ImGui::EndChild();
        ImGui::SameLine(0.f, gap);
        ImGui::BeginChild("##mid", ImVec2(all.x - left - gap, high), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        draw_tools(all.x - left - gap);
        draw_canvas(ImGui::GetContentRegionAvail());
        ImGui::EndChild();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.f);
        draw_bottom(all.x);
        draw_questions();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

} // namespace omsi::ui::map_hub
