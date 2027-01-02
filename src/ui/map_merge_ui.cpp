// "Unir mapas": full-screen planner for omsi::map::merge. Both maps are drawn from above (tile squares +
// road / rail network); the second one is dragged, rotated and raised freely, the 300 m tiles of the new map
// are shown, and bridge tiles are added automatically or by clicking. The union itself runs on a worker
// thread (omsi::map::merge::run_merge) and the new map is opened through the map hub request.

#include "ui/map_hub.hpp"

#include "omsi/map_create.hpp"
#include "omsi/map_merge.hpp"
#include "omsi/utf8_win32.hpp"
#include "ui/i18n.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <memory>
#include <set>
#include <thread>
#include <vector>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
namespace mg = omsi::map::merge;
using i18n::tr_lit;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Side {
    int pick = -1; // index in maps
    std::shared_future<std::shared_ptr<mg::MapPreview>> loading;
    std::shared_ptr<mg::MapPreview> pv;
};

struct MergeState {
    bool open = false;
    bool focus = false;
    std::vector<map::MapSummary> maps;
    Side side[2];
    mg::Placement pl[2];
    bool snap = true;
    bool paint = false;
    std::vector<mg::Cell> bridge;
    // derived (recomputed when something moves)
    bool dirty = true;
    std::vector<mg::Cell> cells[2];
    std::set<mg::Cell> overlap;
    double gap_m = 0.0;
    bool connected = false;
    // view
    double vx = 0.0, vy = 0.0, zoom = 0.05; // world point at the canvas centre, pixels per metre
    bool view_set = false;
    bool dragging_b = false;
    double drag_dx = 0.0, drag_dy = 0.0;
    char folder[128]{};
    char friendly[128]{};
    // job
    std::unique_ptr<mg::Progress> progress;
    std::thread worker;
    std::string error;
    bool huge = false; // over 4000 tiles too
    ~MergeState() {
        if (worker.joinable()) worker.join();
    }
};

MergeState& ms() {
    static MergeState s;
    return s;
}

ImU32 col(std::uint32_t hex, float a = 1.f) { return ImGui::ColorConvertFloat4ToU32(theme::rgb(hex, a)); }

// A line of the merge's report ("60 splines y 1132 objetos ubicados", "Listo: maps\\X") in the interface's language:
// it is looked up with its numbers as %d; what follows "maps\\" is a name and stays.
std::string tr_report(const std::string& line) {
    const auto cut = line.find("maps\\");
    std::string key, out;
    std::vector<std::string> nums;
    for (std::size_t i = 0; i < std::min(cut, line.size());) {
        if (line[i] < '0' || line[i] > '9') { key += line[i++]; continue; }
        std::string n;
        while (i < line.size() && line[i] >= '0' && line[i] <= '9') n += line[i++];
        if (n == "300") key += n; // (the side of a tile)
        else { nums.push_back(n); key += "%d"; }
    }
    const std::string t = tr_lit(key.c_str());
    if (t == key) return line;
    std::size_t k = 0;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (t.compare(i, 2, "%d") == 0 && k < nums.size()) { out += nums[k++]; ++i; }
        else out += t[i];
    }
    return cut == std::string::npos ? out : out + line.substr(cut);
}

bool ready(const Side& s) { return s.pv && s.pv->error.empty(); }

void start_load(int i) {
    auto& s = ms();
    Side& sd = s.side[i];
    sd.pv.reset();
    if (sd.pick < 0 || sd.pick >= static_cast<int>(s.maps.size())) return;
    const fs::path root = omsi_root_for_merge();
    const fs::path dir = s.maps[static_cast<std::size_t>(sd.pick)].dir;
    sd.loading = std::async(std::launch::async, [root, dir]() { return mg::load_preview(root, dir); }).share();
}

void default_name() {
    auto& s = ms();
    if (!ready(s.side[0]) || !ready(s.side[1])) return;
    std::string n = s.side[0].pv->folder + " + " + s.side[1].pv->folder;
    std::snprintf(s.folder, sizeof(s.folder), "%s", n.c_str());
    std::snprintf(s.friendly, sizeof(s.friendly), "%s + %s", s.side[0].pv->friendly.c_str(), s.side[1].pv->friendly.c_str());
}

void snap_b() {
    auto& s = ms();
    if (!s.snap || !ready(s.side[1])) return;
    const double r = std::fmod(std::fabs(s.pl[1].rot_deg), 90.0);
    if (r > 1e-6 && r < 90.0 - 1e-6) return; // only right angles can line up with the grid
    const auto& b = *s.side[1].pv;
    if (b.tiles.empty()) return;
    mg::Placement p0 = s.pl[1];
    p0.tx = p0.ty = 0.0;
    const mg::Xf xf = mg::make_xf(b.pivot_x, b.pivot_y, p0);
    double qx, qy;
    xf.fwd(b.tiles[0].ox, b.tiles[0].oy, qx, qy);
    s.pl[1].tx = std::round((qx + s.pl[1].tx) / mg::kCell) * mg::kCell - qx;
    s.pl[1].ty = std::round((qy + s.pl[1].ty) / mg::kCell) * mg::kCell - qy;
}

void place_b_default() {
    auto& s = ms();
    const auto& a = *s.side[0].pv;
    const auto& b = *s.side[1].pv;
    s.pl[0] = {};
    s.pl[1] = {};
    s.pl[1].tx = (a.max_x + mg::kCell + (b.max_x - b.min_x) * 0.5) - b.pivot_x;
    s.pl[1].ty = a.pivot_y - b.pivot_y;
    snap_b();
    s.pl[1].dz = mg::matching_dz(a, s.pl[0], b, s.pl[1]);
    s.bridge.clear();
    s.dirty = true;
    s.view_set = false;
}

void recompute() {
    auto& s = ms();
    if (!s.dirty || !ready(s.side[0]) || !ready(s.side[1])) return;
    s.dirty = false;
    for (int i = 0; i < 2; ++i) s.cells[i] = mg::covered_cells(*s.side[i].pv, s.pl[i]);
    s.overlap.clear();
    const std::set<mg::Cell> a(s.cells[0].begin(), s.cells[0].end());
    for (const auto& c : s.cells[1])
        if (a.count(c)) s.overlap.insert(c);
    // bridge cells that now sit under a map are not bridges any more
    std::set<mg::Cell> both(a);
    both.insert(s.cells[1].begin(), s.cells[1].end());
    s.bridge.erase(std::remove_if(s.bridge.begin(), s.bridge.end(), [&](const mg::Cell& c) { return both.count(c) != 0; }),
                   s.bridge.end());
    s.gap_m = mg::footprint_gap(*s.side[0].pv, s.pl[0], *s.side[1].pv, s.pl[1]);
    s.connected = mg::cells_connected(s.cells[0], s.cells[1], s.bridge);
}

bool busy() {
    auto& s = ms();
    return s.progress && !s.progress->done;
}

void start_merge() {
    auto& s = ms();
    if (s.worker.joinable()) s.worker.join();
    s.error.clear();
    mg::Plan plan;
    plan.omsi_root = omsi_root_for_merge();
    plan.a_dir = s.side[0].pv->dir;
    plan.b_dir = s.side[1].pv->dir;
    plan.pa = s.pl[0];
    plan.pb = s.pl[1];
    plan.folder = s.folder;
    plan.friendly = s.friendly;
    plan.bridge = s.bridge;
    plan.huge = s.huge;
    s.progress = std::make_unique<mg::Progress>();
    mg::Progress* pr = s.progress.get();
    s.worker = std::thread([plan, pr]() { mg::run_merge(plan, *pr); });
}

// ── canvas ──────────────────────────────────────────────────────────────────

struct View {
    ImVec2 c;
    double vx, vy, z;
    ImVec2 to_screen(double x, double y) const {
        return ImVec2(static_cast<float>(c.x + (x - vx) * z), static_cast<float>(c.y - (y - vy) * z));
    }
    void to_world(ImVec2 p, double& x, double& y) const {
        x = vx + (p.x - c.x) / z;
        y = vy - (p.y - c.y) / z;
    }
};

void fit_view(const ImVec2& size) {
    auto& s = ms();
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (int i = 0; i < 2; ++i) {
        if (!ready(s.side[i])) continue;
        const auto& m = *s.side[i].pv;
        const mg::Xf xf = mg::make_xf(m.pivot_x, m.pivot_y, s.pl[i]);
        for (double cx : {m.min_x, m.max_x})
            for (double cy : {m.min_y, m.max_y}) {
                double wx, wy;
                xf.fwd(cx, cy, wx, wy);
                x0 = (std::min)(x0, wx);
                x1 = (std::max)(x1, wx);
                y0 = (std::min)(y0, wy);
                y1 = (std::max)(y1, wy);
            }
    }
    if (x0 > x1) return;
    s.vx = (x0 + x1) * 0.5;
    s.vy = (y0 + y1) * 0.5;
    s.zoom = (std::min)(size.x / ((x1 - x0) * 1.15 + 1.0), size.y / ((y1 - y0) * 1.15 + 1.0));
    s.view_set = true;
}

bool point_in_b(double wx, double wy) {
    auto& s = ms();
    if (!ready(s.side[1])) return false;
    const auto& b = *s.side[1].pv;
    const mg::Xf xf = mg::make_xf(b.pivot_x, b.pivot_y, s.pl[1]);
    double mx, my;
    xf.inv(wx, wy, mx, my);
    for (const auto& t : b.tiles)
        if (mx >= t.ox && my >= t.oy && mx < t.ox + t.size && my < t.oy + t.size) return true;
    return false;
}

void draw_map(ImDrawList* dl, const View& v, int i, std::uint32_t tint) {
    auto& s = ms();
    const auto& m = *s.side[i].pv;
    const mg::Xf xf = mg::make_xf(m.pivot_x, m.pivot_y, s.pl[i]);
    // tile squares, shaded by height (darker = lower)
    float lo = 1e9f, hi = -1e9f;
    for (const auto& t : m.tiles)
        if (t.has_terrain) {
            lo = (std::min)(lo, t.avg_h);
            hi = (std::max)(hi, t.avg_h);
        }
    for (const auto& t : m.tiles) {
        ImVec2 q[4];
        const double cx[4] = {t.ox, t.ox + t.size, t.ox + t.size, t.ox};
        const double cy[4] = {t.oy, t.oy, t.oy + t.size, t.oy + t.size};
        for (int k = 0; k < 4; ++k) {
            double wx, wy;
            xf.fwd(cx[k], cy[k], wx, wy);
            q[k] = v.to_screen(wx, wy);
        }
        const float hn = hi > lo ? (t.avg_h - lo) / (hi - lo) : 0.5f;
        dl->AddQuadFilled(q[0], q[1], q[2], q[3], col(tint, 0.10f + 0.16f * hn));
        dl->AddQuad(q[0], q[1], q[2], q[3], col(tint, 0.45f), 1.f);
    }
    // roads and rails
    std::vector<ImVec2> pts;
    auto lines = [&](const std::vector<std::vector<float>>& set, ImU32 c, float w) {
        for (const auto& pl : set) {
            pts.clear();
            for (std::size_t k = 0; k + 1 < pl.size(); k += 2) {
                double wx, wy;
                xf.fwd(pl[k], pl[k + 1], wx, wy);
                pts.push_back(v.to_screen(wx, wy));
            }
            if (pts.size() >= 2) dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), c, ImDrawFlags_None, w);
        }
    };
    const float w = static_cast<float>(std::clamp(v.z * 6.0, 1.0, 4.0));
    lines(m.rails, col(theme::muted, 0.55f), 1.f);
    lines(m.roads, col(i == 0 ? theme::text : theme::accent_hi, 0.92f), w);
    // name on the map
    double cx, cy;
    xf.fwd(m.pivot_x, m.max_y, cx, cy);
    const ImVec2 p = v.to_screen(cx, cy);
    const ImVec2 ts = ImGui::CalcTextSize(m.friendly.c_str());
    dl->AddRectFilled(ImVec2(p.x - ts.x * 0.5f - 8.f, p.y - ts.y - 14.f), ImVec2(p.x + ts.x * 0.5f + 8.f, p.y - 4.f),
                      col(theme::crust, 0.85f), 8.f);
    dl->AddText(ImVec2(p.x - ts.x * 0.5f, p.y - ts.y - 9.f), col(tint), m.friendly.c_str());
}

void draw_canvas(const ImVec2& size) {
    auto& s = ms();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##merge_canvas", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hov = ImGui::IsItemHovered();
    const ImVec2 p1(p0.x + size.x, p0.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p0, p1, true);
    dl->AddRectFilled(p0, p1, col(theme::mantle), 12.f);
    if (!ready(s.side[0]) || !ready(s.side[1])) {
        const char* t = tr_lit("Elegí los dos mapas a la izquierda");
        const ImVec2 ts = ImGui::CalcTextSize(t);
        dl->AddText(ImVec2((p0.x + p1.x - ts.x) * 0.5f, (p0.y + p1.y - ts.y) * 0.5f), col(theme::muted), t);
        dl->PopClipRect();
        return;
    }
    if (!s.view_set) fit_view(size);
    View v{ImVec2((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f), s.vx, s.vy, s.zoom};
    ImGuiIO& io = ImGui::GetIO();
    double mwx = 0, mwy = 0;
    v.to_world(io.MousePos, mwx, mwy);

    // input: zoom (wheel), rotate (Ctrl+wheel, Q/E), pan (right/middle drag), move B (left drag), paint bridge
    if (hov && io.MouseWheel != 0.f && !busy()) {
        if (io.KeyCtrl) {
            s.pl[1].rot_deg += io.MouseWheel * (io.KeyShift ? 15.0 : 1.0);
            s.dirty = true;
        } else {
            const double f = std::pow(1.18, io.MouseWheel);
            s.zoom = std::clamp(s.zoom * f, 0.002, 4.0);
            // keep the point under the mouse in place
            s.vx = mwx - (io.MousePos.x - v.c.x) / s.zoom;
            s.vy = mwy + (io.MousePos.y - v.c.y) / s.zoom;
        }
    }
    if (hov && !busy() && !io.WantTextInput) {
        const double step = io.KeyShift ? 15.0 : 1.0;
        if (ImGui::IsKeyPressed(ImGuiKey_Q)) { s.pl[1].rot_deg -= step; s.dirty = true; }
        if (ImGui::IsKeyPressed(ImGuiKey_E)) { s.pl[1].rot_deg += step; s.dirty = true; }
    }
    if (hov && (ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle))) {
        s.vx -= io.MouseDelta.x / s.zoom;
        s.vy += io.MouseDelta.y / s.zoom;
    }
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !busy()) {
        if (!s.paint && point_in_b(mwx, mwy)) {
            s.dragging_b = true;
            s.drag_dx = s.pl[1].tx - mwx;
            s.drag_dy = s.pl[1].ty - mwy;
        } else if (s.paint) {
            const mg::Cell c{static_cast<std::int32_t>(std::floor(mwx / mg::kCell)), static_cast<std::int32_t>(std::floor(mwy / mg::kCell))};
            const auto it = std::find(s.bridge.begin(), s.bridge.end(), c);
            const bool used = std::binary_search(s.cells[0].begin(), s.cells[0].end(), c) ||
                              std::binary_search(s.cells[1].begin(), s.cells[1].end(), c);
            if (it != s.bridge.end()) s.bridge.erase(it);
            else if (!used) s.bridge.push_back(c);
            s.connected = mg::cells_connected(s.cells[0], s.cells[1], s.bridge);
        }
    }
    if (s.dragging_b) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            s.pl[1].tx = mwx + s.drag_dx;
            s.pl[1].ty = mwy + s.drag_dy;
            s.dirty = true;
        } else {
            s.dragging_b = false;
            snap_b();
            s.dirty = true;
        }
    }
    v = View{v.c, s.vx, s.vy, s.zoom};

    // 300 m grid of the new map
    if (s.zoom * mg::kCell > 9.0) {
        double wx0, wy0, wx1, wy1;
        v.to_world(p0, wx0, wy1);
        v.to_world(p1, wx1, wy0);
        const int cx0 = static_cast<int>(std::floor(wx0 / mg::kCell)), cx1 = static_cast<int>(std::floor(wx1 / mg::kCell));
        const int cy0 = static_cast<int>(std::floor(wy0 / mg::kCell)), cy1 = static_cast<int>(std::floor(wy1 / mg::kCell));
        if ((cx1 - cx0) < 400 && (cy1 - cy0) < 400) {
            for (int x = cx0; x <= cx1 + 1; ++x) {
                const float sx = v.to_screen(x * mg::kCell, 0).x;
                dl->AddLine(ImVec2(sx, p0.y), ImVec2(sx, p1.y), col(theme::line, 0.55f));
            }
            for (int y = cy0; y <= cy1 + 1; ++y) {
                const float sy = v.to_screen(0, y * mg::kCell).y;
                dl->AddLine(ImVec2(p0.x, sy), ImVec2(p1.x, sy), col(theme::line, 0.55f));
            }
        }
    }
    auto cell_rect = [&](const mg::Cell& c, ImU32 fill, ImU32 border) {
        const ImVec2 a = v.to_screen(c.first * mg::kCell, (c.second + 1) * mg::kCell);
        const ImVec2 b = v.to_screen((c.first + 1) * mg::kCell, c.second * mg::kCell);
        dl->AddRectFilled(a, b, fill);
        if (border) dl->AddRect(a, b, border, 0.f, 0, 1.5f);
    };
    // tiles the new map gets from B (rotated maps cover more cells than they have tiles)
    for (const auto& c : s.cells[1]) cell_rect(c, col(theme::accent, 0.05f), col(theme::accent, 0.18f));
    draw_map(dl, v, 0, theme::info);
    draw_map(dl, v, 1, theme::accent);
    for (const auto& c : s.overlap) cell_rect(c, col(theme::danger, 0.25f), col(theme::danger, 0.9f));
    for (const auto& c : s.bridge) {
        cell_rect(c, col(theme::success, 0.30f), col(theme::success, 0.95f));
        const ImVec2 a = v.to_screen(c.first * mg::kCell, (c.second + 1) * mg::kCell);
        const ImVec2 b = v.to_screen((c.first + 1) * mg::kCell, c.second * mg::kCell);
        dl->AddLine(a, b, col(theme::success, 0.5f));
        dl->AddLine(ImVec2(a.x, b.y), ImVec2(b.x, a.y), col(theme::success, 0.5f));
    }
    // hover cell in paint mode
    if (hov && s.paint) {
        const mg::Cell c{static_cast<std::int32_t>(std::floor(mwx / mg::kCell)), static_cast<std::int32_t>(std::floor(mwy / mg::kCell))};
        cell_rect(c, col(theme::success, 0.12f), col(theme::success, 0.7f));
    }
    // rotation pivot of B
    {
        const auto& b = *s.side[1].pv;
        double cx, cy;
        mg::make_xf(b.pivot_x, b.pivot_y, s.pl[1]).fwd(b.pivot_x, b.pivot_y, cx, cy);
        const ImVec2 c = v.to_screen(cx, cy);
        dl->AddCircle(c, 7.f, col(theme::accent), 24, 2.f);
        const double r = s.pl[1].rot_deg * kPi / 180.0;
        dl->AddLine(c, ImVec2(c.x + 22.f * static_cast<float>(std::sin(r)), c.y - 22.f * static_cast<float>(std::cos(r))),
                    col(theme::accent), 2.f);
    }
    // status line inside the canvas
    char buf[256];
    std::snprintf(buf, sizeof(buf), "%s %.0f m   ·   %s %.1f°   ·   tile %d, %d   ·   %.0f fps", tr_lit("Distancia"),
                  s.gap_m, tr_lit("Rotación"), s.pl[1].rot_deg, static_cast<int>(std::floor(mwx / mg::kCell)),
                  static_cast<int>(std::floor(mwy / mg::kCell)), io.Framerate);
    dl->AddRectFilled(ImVec2(p0.x + 10.f, p1.y - 34.f), ImVec2(p0.x + 20.f + ImGui::CalcTextSize(buf).x, p1.y - 10.f),
                      col(theme::crust, 0.85f), 8.f);
    dl->AddText(ImVec2(p0.x + 15.f, p1.y - 30.f), col(theme::text), buf);
    const char* help = s.paint ? tr_lit("Clic: agregar / quitar tile de unión · Clic derecho: mover la vista")
                               : tr_lit("Arrastrá el mapa naranja · Ctrl+rueda o Q/E: rotar · Rueda: zoom · Clic derecho: mover la vista");
    const ImVec2 hs = ImGui::CalcTextSize(help);
    dl->AddRectFilled(ImVec2(p1.x - hs.x - 22.f, p0.y + 10.f), ImVec2(p1.x - 10.f, p0.y + 34.f), col(theme::crust, 0.85f), 8.f);
    dl->AddText(ImVec2(p1.x - hs.x - 16.f, p0.y + 14.f), col(theme::muted), help);
    dl->PopClipRect();
}

// ── side panel ──────────────────────────────────────────────────────────────

void map_combo(int i, const char* label) {
    auto& s = ms();
    Side& sd = s.side[i];
    const char* cur = sd.pick >= 0 ? s.maps[static_cast<std::size_t>(sd.pick)].friendly.c_str() : tr_lit("(elegí un mapa)");
    ImGui::TextColored(theme::rgb(i == 0 ? theme::info : theme::accent), "%s", label);
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::BeginCombo(i == 0 ? "##ma" : "##mb", cur)) {
        for (int k = 0; k < static_cast<int>(s.maps.size()); ++k) {
            const auto& m = s.maps[static_cast<std::size_t>(k)];
            std::string l = m.friendly + "  (" + std::to_string(m.tiles) + " tiles" + (m.world_coordinates ? ", WC" : "") + ")##" + std::to_string(k); // (two maps may have the same name)
            if (ImGui::Selectable(l.c_str(), sd.pick == k) && sd.pick != k) {
                sd.pick = k;
                start_load(i);
            }
        }
        ImGui::EndCombo();
    }
    if (sd.loading.valid() && !sd.pv) {
        ImGui::TextColored(theme::rgb(theme::muted), "%s", tr_lit("Leyendo tiles…"));
    } else if (sd.pv && !sd.pv->error.empty()) {
        ImGui::TextColored(theme::rgb(theme::danger), "%s", tr_report(sd.pv->error).c_str());
    } else if (ready(sd)) {
        const auto& m = *sd.pv;
        ImGui::TextColored(theme::rgb(theme::muted), "%d tiles%s · %d splines · %d %s · %d %s", static_cast<int>(m.tiles.size()),
                           m.world_coordinates ? " WorldCoordinates" : "", m.splines, m.objects, tr_lit("objetos"), m.lines,
                           tr_lit("líneas"));
    }
}

void draw_panel() {
    auto& s = ms();
    ImGui::BeginDisabled(busy());
    map_combo(0, tr_lit("Mapa base (queda fijo)"));
    ImGui::Spacing();
    map_combo(1, tr_lit("Mapa que se une (naranja)"));
    if (ready(s.side[0]) && ready(s.side[1]) && ImGui::Button(tr_lit("Intercambiar"))) {
        std::swap(s.side[0], s.side[1]);
        place_b_default();
        default_name();
    }
    ImGui::Separator();
    const bool both = ready(s.side[0]) && ready(s.side[1]);
    ImGui::BeginDisabled(!both);
    ImGui::TextColored(theme::rgb(theme::accent), "%s", tr_lit("Posición del mapa naranja"));
    float rot = static_cast<float>(s.pl[1].rot_deg);
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::SliderFloat("##rot", &rot, -180.f, 180.f, "%.1f°")) {
        s.pl[1].rot_deg = rot;
        s.dirty = true;
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) snap_b();
    for (int a : {-90, -15, -1, 1, 15, 90}) {
        char l[16];
        std::snprintf(l, sizeof(l), "%+d°", a);
        if (ImGui::Button(l)) {
            s.pl[1].rot_deg += a;
            snap_b();
            s.dirty = true;
        }
        if (a != 90) ImGui::SameLine();
    }
    double x = s.pl[1].tx, y = s.pl[1].ty;
    ImGui::SetNextItemWidth(118.f);
    if (ImGui::InputDouble("X##tx", &x, 0.0, 0.0, "%.1f m")) { s.pl[1].tx = x; s.dirty = true; }
    if (ImGui::IsItemDeactivatedAfterEdit()) snap_b();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(118.f);
    if (ImGui::InputDouble("Y##ty", &y, 0.0, 0.0, "%.1f m")) { s.pl[1].ty = y; s.dirty = true; }
    if (ImGui::IsItemDeactivatedAfterEdit()) snap_b();
    if (ImGui::Checkbox(tr_lit("Alinear a la grilla de 300 m"), &s.snap) && s.snap) { snap_b(); s.dirty = true; }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr_lit("Con 0°, 90°, 180° o 270° los tiles quedan justo sobre la grilla y el terreno se copia sin remuestrear."));
    ImGui::Spacing();
    ImGui::TextColored(theme::rgb(theme::accent), "%s", tr_lit("Altura"));
    float dza = static_cast<float>(s.pl[0].dz), dzb = static_cast<float>(s.pl[1].dz);
    ImGui::SetNextItemWidth(100.f);
    if (ImGui::DragFloat(tr_lit("base (m)"), &dza, 0.1f, -500.f, 500.f, "%.2f")) s.pl[0].dz = dza;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100.f);
    if (ImGui::DragFloat(tr_lit("naranja (m)"), &dzb, 0.1f, -500.f, 500.f, "%.2f")) s.pl[1].dz = dzb;
    if (both && ImGui::Button(tr_lit("Igualar alturas donde se juntan")))
        s.pl[1].dz = mg::matching_dz(*s.side[0].pv, s.pl[0], *s.side[1].pv, s.pl[1]);
    ImGui::Separator();
    ImGui::TextColored(theme::rgb(theme::success), "%s", tr_lit("Tiles de unión"));
    if (ImGui::Button(tr_lit("Automático (camino más corto)"))) {
        recompute();
        s.bridge = mg::auto_bridge(s.cells[0], s.cells[1]);
        s.connected = mg::cells_connected(s.cells[0], s.cells[1], s.bridge);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Borrar"))) {
        s.bridge.clear();
        s.connected = mg::cells_connected(s.cells[0], s.cells[1], s.bridge);
    }
    ImGui::Checkbox(tr_lit("Elegir tiles con clic"), &s.paint);
    ImGui::EndDisabled();
    ImGui::Separator();
    if (both) {
        const int gap_tiles = static_cast<int>(std::ceil(s.gap_m / mg::kCell - 1e-6));
        ImGui::Text("%s: %.0f m (%d %s)", tr_lit("Distancia entre los mapas"), s.gap_m, gap_tiles, tr_lit("tiles"));
        ImGui::Text("%s: %d + %d + %d %s", tr_lit("Tiles del mapa nuevo"), static_cast<int>(s.cells[0].size()),
                    static_cast<int>(s.cells[1].size()), static_cast<int>(s.bridge.size()), tr_lit("de unión"));
        if (!s.overlap.empty())
            ImGui::TextColored(theme::rgb(theme::danger), "%d %s", static_cast<int>(s.overlap.size()),
                               tr_lit("tiles se superponen (manda el terreno del mapa base)"));
        if (s.connected) ImGui::TextColored(theme::rgb(theme::success), "%s", tr_lit("Los mapas quedan unidos"));
        else ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Falta al menos un tile que toque los dos mapas"));
        if (s.side[0].pv->world_coordinates || s.side[1].pv->world_coordinates)
            ImGui::TextWrapped("%s", tr_lit("Los mapas con WorldCoordinates se pasan a tiles normales de 300 m."));
    }
    ImGui::Separator();
    ImGui::TextColored(theme::rgb(theme::accent), "%s", tr_lit("Mapa nuevo"));
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##folder", tr_lit("Carpeta en maps\\"), s.folder, sizeof(s.folder));
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##friendly", tr_lit("Nombre que muestra OMSI"), s.friendly, sizeof(s.friendly));
    const std::string bad = map::invalid_map_folder_reason(omsi_root_for_merge(), s.folder);
    if (!bad.empty() && s.folder[0]) ImGui::TextColored(theme::rgb(theme::danger), "%s", tr_lit(bad.c_str()));
    draw_map_place(false);
    ImGui::Checkbox(tr_lit("Permitir más de 4000 tiles"), &s.huge);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Un mapa así tarda mucho en unirse, ocupa varios GB y OMSI 2 puede no abrirlo."));
    ImGui::EndDisabled();
}

// Always visible under the panel.
void draw_create_button() {
    auto& s = ms();
    const bool both = ready(s.side[0]) && ready(s.side[1]);
    const bool bad = !map::invalid_map_folder_reason(omsi_root_for_merge(), s.folder).empty();
    const bool can = both && s.connected && !bad && s.folder[0] && !busy();
    ImGui::BeginDisabled(!can);
    ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent, can ? 0.9f : 0.35f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(theme::accent_hi));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(can ? theme::crust : theme::muted));
    if (ImGui::Button(tr_lit("Crear mapa unido"), ImVec2(-1.f, 40.f))) {
        recompute();
        start_merge();
    }
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
}

// Progress / result of the union, as a card over the preview.
void draw_job_card(const ImVec2& center) {
    auto& s = ms();
    if (!s.progress) return;
    auto& pr = *s.progress;
    std::string stage;
    std::vector<std::string> rep;
    bool done, ok = false;
    std::string err;
    fs::path cfg;
    {
        std::lock_guard lk(pr.mu);
        stage = pr.stage;
        done = pr.done;
        if (done) {
            rep = pr.report;
            ok = pr.ok;
            err = pr.error;
            cfg = pr.global_cfg;
        }
    }
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560.f, 0.f));
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::rgb(theme::base, 0.98f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.f, 18.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.f);
    if (ImGui::Begin("##merge_job", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextColored(theme::rgb(theme::accent), "%s",
                           !done ? tr_lit("Uniendo mapas…") : ok ? tr_lit("Mapa unido creado") : tr_lit("No se pudo unir"));
        ImGui::ProgressBar(done && ok ? 1.f : pr.frac.load(), ImVec2(-1.f, 0.f), tr_report(stage).c_str());
        if (done) {
            ImGui::Spacing();
            for (const auto& l : rep) ImGui::TextWrapped("%s", tr_report(l).c_str());
            if (!ok) ImGui::TextColored(theme::rgb(theme::danger), "%s", tr_report(err).c_str());
            ImGui::Spacing();
            if (ok && ImGui::Button(tr_lit("Abrir el mapa unido"), ImVec2(250.f, 34.f))) {
                request_open_map(cfg);
                s.open = false;
                s.progress.reset();
            }
            if (ok) ImGui::SameLine();
            if (ImGui::Button(ok ? tr_lit("Seguir acá") : tr_lit("Volver"), ImVec2(ok ? 0.f : 250.f, 34.f))) {
                if (s.worker.joinable()) s.worker.join();
                s.progress.reset();
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

} // namespace

void open_merge() {
    auto& s = ms();
    s.open = true;
    s.focus = true;
    s.maps = map::list_omsi_maps(omsi_root_for_merge());
}

void draw_merge() {
    auto& s = ms();
    if (!s.open) return;
    for (int i = 0; i < 2; ++i) {
        Side& sd = s.side[i];
        if (sd.loading.valid() && !sd.pv &&
            sd.loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            sd.pv = sd.loading.get();
            if (ready(s.side[0]) && ready(s.side[1])) {
                place_b_default();
                default_name();
            }
        }
    }
    recompute();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 job_center(vp->Pos.x + vp->Size.x * 0.6f, vp->Pos.y + vp->Size.y * 0.5f);
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    if (s.focus) {
        ImGui::SetNextWindowFocus();
        s.focus = false;
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::rgb(theme::crust, 0.99f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.f, 18.f));
    const ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##feditor_map_merge", nullptr, fl)) {
        if (ImFont* tf = ui_font_title()) ImGui::PushFont(tf);
        ImGui::SetWindowFontScale(1.5f);
        ImGui::TextColored(theme::rgb(theme::accent), "%s", tr_lit("Unir mapas"));
        ImGui::SetWindowFontScale(1.f);
        if (ui_font_title()) ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextColored(theme::rgb(theme::muted), "  %s",
                           tr_lit("Dos mapas en uno nuevo: ubicalos, rotalos, ajustá la altura y unilos con tiles."));
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 120.f);
        ImGui::BeginDisabled(busy());
        if (ImGui::Button(tr_lit("Cerrar (Esc)")) || (!busy() && ImGui::IsKeyPressed(ImGuiKey_Escape))) s.open = false;
        ImGui::EndDisabled();
        const float panel_w = 380.f;
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::BeginGroup();
        ImGui::BeginChild("##merge_panel", ImVec2(panel_w, avail.y - 50.f), false);
        draw_panel();
        ImGui::EndChild();
        ImGui::SetNextItemWidth(panel_w);
        ImGui::PushItemWidth(panel_w);
        ImGui::BeginChild("##merge_go", ImVec2(panel_w, 44.f), false, ImGuiWindowFlags_NoScrollbar);
        draw_create_button();
        ImGui::EndChild();
        ImGui::PopItemWidth();
        ImGui::EndGroup();
        ImGui::SameLine(0.f, 16.f);
        const ImVec2 cpos = ImGui::GetCursorScreenPos();
        const ImVec2 csize(avail.x - panel_w - 16.f, avail.y);
        draw_canvas(csize);
        job_center = ImVec2(cpos.x + csize.x * 0.5f, cpos.y + csize.y * 0.5f);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (s.progress) {
        if (s.progress->done && s.worker.joinable()) s.worker.join();
        draw_job_card(job_center);
    }
}

bool merge_is_open() { return ms().open; }

} // namespace omsi::ui::map_hub
