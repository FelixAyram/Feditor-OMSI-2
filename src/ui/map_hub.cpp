#include "ui/map_hub.hpp"

#include "omsi/game_text.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_elsewhere.hpp"
#include "omsi/map_update.hpp"
#include <optional>
#include "omsi/map_restore_points.hpp"
#include "omsi/logger.hpp"
#include "omsi/options.hpp"
#include "gfx/gfx_backend.hpp"
#include "ui/i18n.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/launcher.hpp"
#include "ui/map_editor_imgui_panel.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <future>
#include <utility>
#include <vector>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
using i18n::tr_lit;

namespace {

struct State {
    fs::path omsi_root;
    fs::path live_map;

    bool browser = false;
    bool browser_focus = false;
    std::vector<map::MapSummary> maps;
    std::future<std::vector<map::MapSummary>> reading; // (every global.cfg there is: on a worker)
    bool read_again = false; // asked for while it was reading
    bool ask_settings = false;
    bool behind = false; // the settings are in front
    char search[96]{};
    fs::path other_root;    // OMSI folder chosen here (the open editor keeps its own until a map of it is opened)
    bool view_only = false; // open to look at, without the edit copy

    bool new_map = false;
    bool new_map_focus = false;
    char folder[128]{};
    char friendly[128]{};
    char description[512]{};
    int kind = 3; // 0 classic, 1 world coordinates, 2 a real place with its streets, 3 out of a bus line
    int around = 300; // kind 2: metres
    char coords[256]{};
    std::string create_error;
    std::string root_error;

    bool coords_win = false;
    char conv[256]{};

    bool geo_win = false;
    bool geo_focus = false;
    int geo_then = 0;
    int geo_redo = 0;
    char geo[256]{};

    bool restore = false;
    std::vector<map::RestorePoint> points;
    char key_name[96]{};
    std::string pending_restore; // id waiting for confirmation
    std::string status;

    Request request;
};

State& st() {
    static State s;
    return s;
}

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

std::string fmt_time(std::int64_t t) {
    if (t <= 0) return "-";
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm lt{};
    localtime_s(&lt, &tt);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d/%02d/%04d %02d:%02d", lt.tm_mday, lt.tm_mon + 1, lt.tm_year + 1900,
                  lt.tm_hour, lt.tm_min);
    return buf;
}

std::string fmt_bytes(std::uint64_t b) {
    char buf[32];
    if (b >= (1ull << 20)) std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(b) / (1024.0 * 1024.0));
    else std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(b) / 1024.0);
    return buf;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

fs::path maps_root() { return st().other_root.empty() ? st().omsi_root : st().other_root; }
void refresh_maps() {
    auto& s = st();
    if (s.reading.valid()) s.read_again = true;
    else s.reading = std::async(std::launch::async, [root = maps_root()] { return map::list_omsi_maps(root, true); });
}
void take_maps() { // once per picture of the explorer
    auto& s = st();
    if (!s.reading.valid() || s.reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    s.maps = s.reading.get();
    if (std::exchange(s.read_again, false)) refresh_maps();
}
void refresh_points() {
    st().points = st().live_map.empty() ? std::vector<map::RestorePoint>{} : map::restore_list_points(st().live_map);
}

ImU32 col(std::uint32_t hex, float a = 1.f) { return ImGui::ColorConvertFloat4ToU32(theme::rgb(hex, a)); }

// Result lines of a parsed coordinate (used by the converter and the new-map wizard).
void draw_coords_result(const char* text, bool with_copy) {
    double lat = 0, lon = 0;
    if (text[0] == '\0') {
        ImGui::TextDisabled("%s", tr_lit("Ejemplos: -34.6037, -58.3816 · un link de Google Maps · 34°36'13\"S 58°22'53\"W"));
        return;
    }
    if (!map::parse_lat_lon(text, lat, lon)) {
        ImGui::TextColored(theme::rgb(theme::danger), "%s", tr_lit("No entiendo esas coordenadas"));
        return;
    }
    const auto t = map::world_tile_from_lat_lon(lat, lon);
    char tile[64], local[64], ll[64], url[64], size[48];
    std::snprintf(ll, sizeof(ll), "%.6f, %.6f", lat, lon);
    std::snprintf(tile, sizeof(tile), "tile_%d_%d.map", static_cast<int>(t.grid_x), static_cast<int>(t.grid_y));
    std::snprintf(local, sizeof(local), "%.1f  %.1f", t.local_x, t.local_y);
    std::snprintf(url, sizeof(url), "x=%d  y=%d", t.url_x, t.url_y);
    std::snprintf(size, sizeof(size), "%.1f m", t.tile_size_m);
    if (ImGui::BeginTable("##wc", with_copy ? 3 : 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
        auto row = [&](const char* k, const char* v, int id) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(theme::rgb(theme::muted), "%s", k);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(v);
            if (with_copy) {
                ImGui::TableNextColumn();
                ImGui::PushID(id);
                if (ImGui::SmallButton(tr_lit("Copiar"))) ImGui::SetClipboardText(v);
                ImGui::PopID();
            }
        };
        row(tr_lit("Latitud, longitud"), ll, 1);
        row(tr_lit("Tile WorldCoordinates"), tile, 2);
        row(tr_lit("Posición en el tile (m, desde la esquina SO)"), local, 3);
        row(tr_lit("Tamaño del tile"), size, 4);
        row(tr_lit("Tile aéreo z16"), url, 5);
        ImGui::EndTable();
    }
}

void draw_browser() {
    auto& s = st();
    take_maps();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    if (s.browser_focus) {
        ImGui::SetNextWindowFocus();
        s.browser_focus = false;
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::rgb(theme::crust, 0.985f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(40.f, 28.f));
    const ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                (proton_window_open() || cleaner_window_open() || map_move_open() || s.behind ? ImGuiWindowFlags_NoBringToFrontOnFocus : 0); // (it stays below those)
    if (ImGui::Begin("##feditor_map_browser", nullptr, fl)) {
        if (ImFont* tf = ui_font_title()) ImGui::PushFont(tf);
        ImGui::SetWindowFontScale(1.7f);
        ImGui::TextColored(theme::rgb(theme::accent), "%s", tr_lit("Mapas de OMSI 2"));
        ImGui::SetWindowFontScale(1.f);
        if (ui_font_title()) ImGui::PopFont();
        if (s.maps.empty() && s.reading.valid()) ImGui::TextColored(theme::rgb(theme::muted), "%s", tr_lit("Leyendo la lista de mapas…"));
        else
            ImGui::TextColored(theme::rgb(theme::muted), "%d %s  ·  %s", static_cast<int>(s.maps.size()),
                               tr_lit("mapas instalados"), u8(maps_root() / "maps").c_str());
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 470.f);
        ImGui::SetNextItemWidth(260.f);
        ImGui::InputTextWithHint("##search", tr_lit("Buscar mapa…"), s.search, sizeof(s.search));
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Actualizar"))) refresh_maps();
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cerrar (Esc)")) || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !s.new_map && !map_move_open() && !s.behind && !cleaner_window_open() && !proton_window_open()))
            s.browser = false;
        if (ImGui::Button(tr_lit("Ajustes"))) s.ask_settings = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Gráficos, distancia, sonido, tráfico y controles, sin abrir un mapa."));
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Limpiar OMSI…"))) open_cleaner_window();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Objetos, splines y texturas que ningún mapa usa, con lo que ocupan, para liberar espacio."));
        ImGui::SameLine();
        // (what the old start window had besides the list)
        if (ImGui::Button(tr_lit("Cambiar carpeta de OMSI 2..."))) {
            if (const auto dir = launcher::browse_omsi_root(static_cast<HWND>(vp->PlatformHandleRaw))) {
                if (options::is_valid_omsi_root(*dir)) {
                    s.other_root = dir->lexically_normal();
                    options::save_omsi_root(s.other_root);
                    s.root_error.clear();
                    refresh_maps();
                } else s.root_error = tr_lit("Esa carpeta no parece OMSI 2: falta Omsi.exe o maps.");
            }
        }
        ImGui::SameLine();
        ImGui::Checkbox(tr_lit("Abrir sólo para ver"), &s.view_only);
        ImGui::SameLine(0.f, 24.f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr_lit("Gráficos"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(170.f);
        {
            using gfx::backend::Kind;
            const Kind now = gfx::backend::saved();
            if (ImGui::BeginCombo("##gfx", tr_lit(gfx::backend::label(now)))) {
                for (const Kind k : {Kind::Auto, Kind::D3D12, Kind::Vulkan, Kind::OpenGL, Kind::Warp})
                    if (ImGui::Selectable(tr_lit(gfx::backend::label(k)), k == now)) gfx::backend::save(k);
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Se aplica la próxima vez que abras Feditor."));
        }
        ImGui::SameLine(0.f, 24.f);
        if (ImGui::Button("BeamNG.drive...")) {
            s.request.kind = Request::Kind::OpenBeamng;
            s.browser = false;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Cierra este editor y abre Feditor para los niveles de BeamNG.drive."));
        ImGui::SameLine(0.f, 24.f);
        if (ImGui::Button(tr_lit("Convertir mapas y buses"))) open_convert_window(false);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Mapas y buses entre OMSI 2 y Proton Bus, en los dos sentidos."));
        if (!s.root_error.empty()) ImGui::TextColored(theme::rgb(theme::danger), "%s", s.root_error.c_str());
        ImGui::Dummy(ImVec2(0.f, 10.f));

        const float card_w = 250.f, img_h = 141.f, card_h = img_h + 62.f, gap = 18.f;
        const float avail = ImGui::GetContentRegionAvail().x;
        const int cols = (std::max)(1, static_cast<int>((avail + gap) / (card_w + gap)));
        ImGui::BeginChild("##cards", ImVec2(0.f, 0.f), false);
        ImGui::BeginDisabled(s.new_map); // the wizard sits on top
        const std::string needle = lower(s.search);
        int idx = 0;
        auto place = [&]() {
            if (idx % cols != 0) ImGui::SameLine(0.f, gap);
            ++idx;
        };
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // "+" card: new map from OMSI's template
        {
            place();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##new", ImVec2(card_w, card_h));
            const bool hov = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked()) open_new_map();
            const ImVec2 p1(p0.x + card_w, p0.y + card_h);
            dl->AddRectFilled(p0, p1, col(hov ? theme::surface_hi : theme::mantle), 12.f);
            dl->AddRect(p0, p1, col(theme::accent, hov ? 1.f : 0.55f), 12.f, 0, 2.f);
            const ImVec2 c(p0.x + card_w * 0.5f, p0.y + img_h * 0.5f + 6.f);
            dl->AddCircleFilled(c, 34.f, col(theme::accent, hov ? 1.f : 0.85f), 40);
            dl->AddLine(ImVec2(c.x - 15.f, c.y), ImVec2(c.x + 15.f, c.y), col(theme::crust), 5.f);
            dl->AddLine(ImVec2(c.x, c.y - 15.f), ImVec2(c.x, c.y + 15.f), col(theme::crust), 5.f);
            const char* t1 = tr_lit("Crear mapa nuevo");
            const char* t2 = tr_lit("desde la plantilla de OMSI");
            const ImVec2 s1 = ImGui::CalcTextSize(t1), s2 = ImGui::CalcTextSize(t2);
            dl->AddText(ImVec2(c.x - s1.x * 0.5f, p0.y + img_h + 10.f), col(theme::text), t1);
            dl->AddText(ImVec2(c.x - s2.x * 0.5f, p0.y + img_h + 32.f), col(theme::muted), t2);
        }
        // "Unir mapas" card
        {
            place();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##merge", ImVec2(card_w, card_h));
            const bool hov = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked()) open_merge();
            const ImVec2 p1(p0.x + card_w, p0.y + card_h);
            dl->AddRectFilled(p0, p1, col(hov ? theme::surface_hi : theme::mantle), 12.f);
            dl->AddRect(p0, p1, col(theme::info, hov ? 1.f : 0.55f), 12.f, 0, 2.f);
            const ImVec2 c(p0.x + card_w * 0.5f, p0.y + img_h * 0.5f + 6.f);
            dl->AddRectFilled(ImVec2(c.x - 52.f, c.y - 22.f), ImVec2(c.x - 8.f, c.y + 22.f), col(theme::info, hov ? 0.9f : 0.7f), 6.f);
            dl->AddRectFilled(ImVec2(c.x + 8.f, c.y - 30.f), ImVec2(c.x + 52.f, c.y + 14.f), col(theme::accent, hov ? 0.9f : 0.7f), 6.f);
            dl->AddLine(ImVec2(c.x - 10.f, c.y), ImVec2(c.x + 10.f, c.y - 8.f), col(theme::success), 4.f);
            const char* t1 = tr_lit("Unir mapas");
            const char* t2 = tr_lit("dos mapas en uno nuevo");
            const ImVec2 s1 = ImGui::CalcTextSize(t1), s2 = ImGui::CalcTextSize(t2);
            dl->AddText(ImVec2(c.x - s1.x * 0.5f, p0.y + img_h + 10.f), col(theme::text), t1);
            dl->AddText(ImVec2(c.x - s2.x * 0.5f, p0.y + img_h + 32.f), col(theme::muted), t2);
        }
        // a map out of a bus line
        {
            place();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##route", ImVec2(card_w, card_h));
            const bool hov = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked()) open_route_import();
            const ImVec2 p1(p0.x + card_w, p0.y + card_h);
            dl->AddRectFilled(p0, p1, col(hov ? theme::surface_hi : theme::mantle), 12.f);
            dl->AddRect(p0, p1, col(theme::success, hov ? 1.f : 0.55f), 12.f, 0, 2.f);
            const ImVec2 c(p0.x + card_w * 0.5f, p0.y + img_h * 0.5f + 6.f);
            const ImU32 g = col(theme::success, hov ? 1.f : 0.85f);
            const ImVec2 way[4] = {ImVec2(c.x - 62.f, c.y + 26.f), ImVec2(c.x - 22.f, c.y - 18.f), ImVec2(c.x + 20.f, c.y + 14.f), ImVec2(c.x + 62.f, c.y - 28.f)};
            dl->AddPolyline(way, 4, g, 0, 6.f);
            for (const auto& q : way) {
                dl->AddCircleFilled(q, 9.f, g, 24);
                dl->AddCircleFilled(q, 4.5f, col(theme::crust), 20);
            }
            const char* t1 = tr_lit("Desde una línea de colectivo");
            const char* t2 = tr_lit("calles, casas, paradas y horarios");
            const ImVec2 s1 = ImGui::CalcTextSize(t1), s2 = ImGui::CalcTextSize(t2);
            dl->AddText(ImVec2(c.x - s1.x * 0.5f, p0.y + img_h + 10.f), col(theme::text), t1);
            dl->AddText(ImVec2(c.x - s2.x * 0.5f, p0.y + img_h + 32.f), col(theme::muted), t2);
        }
        // to and from Proton Bus
        {
            place();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##proton", ImVec2(card_w, card_h));
            const bool hov = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked()) open_proton_window(true);
            const ImVec2 p1(p0.x + card_w, p0.y + card_h);
            dl->AddRectFilled(p0, p1, col(hov ? theme::surface_hi : theme::mantle), 12.f);
            dl->AddRect(p0, p1, col(theme::warning, hov ? 1.f : 0.55f), 12.f, 0, 2.f);
            const ImVec2 c(p0.x + card_w * 0.5f, p0.y + img_h * 0.5f + 6.f);
            const ImU32 g = col(theme::warning, hov ? 1.f : 0.85f);
            for (const float d : {-1.f, 1.f}) {
                const float y = c.y + d * 13.f;
                dl->AddLine(ImVec2(c.x - 46.f, y), ImVec2(c.x + 46.f, y), g, 6.f);
                dl->AddTriangleFilled(ImVec2(c.x + d * 62.f, y), ImVec2(c.x + d * 42.f, y - 12.f), ImVec2(c.x + d * 42.f, y + 12.f), g);
            }
            const char* t1 = tr_lit("Convertir mapas y buses");
            const char* t2 = "Proton Bus <-> OMSI 2";
            const ImVec2 s1 = ImGui::CalcTextSize(t1), s2 = ImGui::CalcTextSize(t2);
            dl->AddText(ImVec2(c.x - s1.x * 0.5f, p0.y + img_h + 10.f), col(theme::text), t1);
            dl->AddText(ImVec2(c.x - s2.x * 0.5f, p0.y + img_h + 32.f), col(theme::muted), t2);
        }
        for (const auto& m : s.maps) {
            if (!needle.empty() && lower(m.friendly).find(needle) == std::string::npos &&
                lower(m.folder).find(needle) == std::string::npos)
                continue;
            place();
            ImGui::PushID(m.folder.c_str());
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::SetNextItemAllowOverlap(); // (its button «Conducir»)
            ImGui::InvisibleButton("##card", ImVec2(card_w, card_h));
            const bool hov = ImGui::IsItemHovered();
            std::error_code eq_ec;
            const bool current = !m.missing && !s.live_map.empty() && fs::equivalent(m.dir, s.live_map, eq_ec);
            ImGui::OpenPopupOnItemClick("##disk", ImGuiPopupFlags_MouseButtonRight);
            if (ImGui::IsItemClicked() && !m.missing) {
                s.request.kind = Request::Kind::OpenMap;
                s.request.global_cfg = m.dir / "global.cfg";
                s.request.omsi_root = s.other_root;
                s.request.view_only = s.view_only;
                s.browser = false;
            }
            if (hov && m.missing) ImGui::SetTooltip("%s\n%s", tr_lit("No disponible: el disco donde está no está conectado, o la carpeta ya no existe."), u8(m.real).c_str());
            else if (hov) ImGui::SetTooltip("%s\n%s%s", u8(m.dir).c_str(), m.real.empty() ? "" : (u8(m.real) + "\n").c_str(), tr_lit("Clic para abrir"));
            const ImVec2 p1(p0.x + card_w, p0.y + card_h);
            const ImVec2 i1(p1.x, p0.y + img_h);
            dl->AddRectFilled(p0, p1, col(hov ? theme::surface_hi : theme::base), 12.f);
            bool drew = false;
            if (!m.picture.empty()) {
                const auto pv = texture_preview(m.picture, 400);
                if (pv.id != 0 && pv.w > 0 && pv.h > 0) {
                    // cover the 16:9 box: crop the picture's longer side
                    const float box = card_w / img_h, pic = static_cast<float>(pv.w) / static_cast<float>(pv.h);
                    ImVec2 uv0(0.f, 0.f), uv1(1.f, 1.f);
                    if (pic > box) {
                        const float k = box / pic;
                        uv0.x = (1.f - k) * 0.5f;
                        uv1.x = 1.f - uv0.x;
                    } else {
                        const float k = pic / box;
                        uv0.y = (1.f - k) * 0.5f;
                        uv1.y = 1.f - uv0.y;
                    }
                    dl->AddImageRounded(static_cast<ImTextureID>(pv.id), p0, i1, uv0, uv1, IM_COL32_WHITE, 12.f,
                                        ImDrawFlags_RoundCornersTop);
                    drew = true;
                }
            }
            if (!drew) {
                dl->AddRectFilled(p0, i1, col(theme::surface), 12.f, ImDrawFlags_RoundCornersTop);
                std::string ini;
                for (std::size_t k = 0; k < m.friendly.size() && ini.size() < 2; ++k)
                    if (std::isalnum(static_cast<unsigned char>(m.friendly[k])) &&
                        (k == 0 || m.friendly[k - 1] == ' ' || m.friendly[k - 1] == '-'))
                        ini.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(m.friendly[k]))));
                ImFont* tf = ui_font_title();
                const float glyph = 44.f;
                const ImVec2 ts = tf ? tf->CalcTextSizeA(glyph, FLT_MAX, 0.f, ini.c_str()) : ImGui::CalcTextSize(ini.c_str());
                dl->AddText(tf, glyph, ImVec2((p0.x + i1.x - ts.x) * 0.5f, (p0.y + i1.y - ts.y) * 0.5f), col(theme::muted), ini.c_str());
            }
            if (hov || current) dl->AddRect(p0, p1, col(current ? theme::selection : theme::accent), 12.f, 0, 2.f);
            ImGui::PushClipRect(p0, ImVec2(p1.x - 10.f, p1.y), true);
            dl->AddText(ImVec2(p0.x + 12.f, p0.y + img_h + 10.f), col(theme::text), omsi::text::on_screen(m.friendly).c_str());
            char info[160];
            if (m.missing) std::snprintf(info, sizeof(info), "%s", tr_lit("No disponible"));
            else std::snprintf(info, sizeof(info), "%s · %d %s", m.folder.c_str(), m.tiles, m.tiles == 1 ? "tile" : "tiles");
            dl->AddText(ImVec2(p0.x + 12.f, p0.y + img_h + 32.f), col(theme::muted), info);
            ImGui::PopClipRect();
            float bx = p0.x + 10.f;
            auto badge = [&](const char* t, std::uint32_t c) {
                const ImVec2 ts = ImGui::CalcTextSize(t);
                const ImVec2 b0(bx, p0.y + 10.f), b1(bx + ts.x + 14.f, p0.y + 14.f + ts.y + 4.f);
                dl->AddRectFilled(b0, b1, col(theme::crust, 0.82f), 8.f);
                dl->AddText(ImVec2(b0.x + 7.f, b0.y + 2.f), col(c), t);
                bx = b1.x + 6.f;
            };
            if (current) badge(tr_lit("ABIERTO"), theme::selection);
            if (m.missing) badge(tr_lit("NO DISPONIBLE"), theme::danger);
            else if (!m.real.empty()) badge(tr_lit("OTRO DISCO"), theme::muted);
            if (m.world_coordinates) badge("WorldCoordinates", theme::info);
            ImGui::SetCursorScreenPos(ImVec2(p0.x + 10.f, p0.y + img_h - ImGui::GetFrameHeight() - 10.f));
            if (ImGui::Button("...##more")) ImGui::OpenPopup("##disk");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("En qué disco está"));
            if (ImGui::BeginPopup("##disk")) {
                if (m.missing) {
                    ImGui::TextDisabled("%s", u8(m.real).c_str());
                    if (ImGui::MenuItem(tr_lit("Conecté el disco: buscar de nuevo"))) refresh_maps();
                    if (ImGui::MenuItem(tr_lit("Quitarlo de la lista (sus archivos no se borran)"))) {
                        if (map::elsewhere::drop_link(m.dir)) log::info("maps: link taken away: " + u8(m.dir) + ", its files stay in " + u8(m.real));
                        refresh_maps();
                    }
                } else if (m.real.empty()) {
                    if (ImGui::MenuItem(tr_lit("Mover a otro disco…"))) open_map_move(m.dir, false);
                } else if (ImGui::MenuItem(tr_lit("Traer a la carpeta de OMSI…"))) open_map_move(m.dir, true);
                ImGui::EndPopup();
            }
            if (!m.missing) { // to play there, nothing else: no edit copy, and the map stays as it is
                const char* t = tr_lit("Conducir");
                const ImVec2 b(ImGui::CalcTextSize(t).x + 22.f, ImGui::GetFrameHeight());
                ImGui::SetCursorScreenPos(ImVec2(p1.x - b.x - 10.f, p0.y + img_h - b.y - 10.f));
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(34, 128, 72, 235));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(42, 150, 86, 255));
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 255, 255, 255));
                if (ImGui::Button((std::string(t) + "##play").c_str(), b)) {
                    s.browser = false;
                    if (current && s.other_root.empty()) request_play();
                    else {
                        s.request = {};
                        s.request.kind = Request::Kind::OpenMap;
                        s.request.global_cfg = m.dir / "global.cfg";
                        s.request.omsi_root = s.other_root;
                        s.request.view_only = s.request.play = true;
                    }
                }
                ImGui::PopStyleColor(3);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Abre el mapa sólo para jugar, sin copiarlo ni cambiarlo. Sirve para cualquier mapa instalado, también los de otros."));
            }
            ImGui::SetCursorScreenPos(p0); // (the next card goes beside this one, not beside its button)
            ImGui::Dummy(ImVec2(card_w, card_h));
            ImGui::PopID();
        }
        ImGui::EndDisabled();
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void draw_new_map() {
    auto& s = st();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(620.f, 0.f), ImGuiCond_Appearing);
    if (s.new_map_focus || s.browser) { // over the full-screen browser, it stays in front
        ImGui::SetNextWindowFocus();
        s.new_map_focus = false;
    }
    if (!ImGui::Begin(tr_lit("Crear mapa nuevo###feditor_new_map"), &s.new_map,
                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    const auto tmpl = map::omsi_new_map_template(s.omsi_root);
    std::error_code ec;
    const bool have_tmpl = fs::exists(tmpl / "global.cfg", ec);
    ImGui::SeparatorText(tr_lit("¿Cómo empieza el mapa?"));
    ImGui::RadioButton(tr_lit("Con una línea de colectivo: su recorrido, calles, casas y paradas"), &s.kind, 3);
    ImGui::RadioButton(tr_lit("Con las calles de un lugar real, sin línea"), &s.kind, 2);
    ImGui::RadioButton(tr_lit("Vacío, en un lugar real (WorldCoordinates)"), &s.kind, 1);
    ImGui::RadioButton(tr_lit("Vacío y ficticio (empieza en el tile 0,0)"), &s.kind, 0);
    ImGui::Spacing();
    ImGui::TextColored(theme::rgb(theme::muted), "%s", tr_lit("Usa la plantilla que trae OMSI (la misma de su editor):"));
    ImGui::TextColored(theme::rgb(have_tmpl ? theme::success : theme::danger), "%s%s", u8(tmpl).c_str(),
                       have_tmpl ? "" : tr_lit("  (no está)"));
    ImGui::Separator();
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##folder", tr_lit("Carpeta del mapa (ej. Mi Ciudad)"), s.folder, sizeof(s.folder));
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##friendly", tr_lit("Nombre que muestra OMSI (opcional)"), s.friendly, sizeof(s.friendly));
    ImGui::InputTextMultiline("##desc", s.description, sizeof(s.description), ImVec2(-1.f, 54.f));
    if (s.description[0] == '\0' && !ImGui::IsItemActive()) {
        const ImVec2 r = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddText(ImVec2(r.x + 8.f, r.y + 6.f), col(theme::disabled), tr_lit("Descripción (opcional)"));
    }
    double lat = 0, lon = 0;
    bool coords_ok = true;
    if (s.kind == 1 || s.kind == 2) {
        ImGui::Indent();
        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##coords", tr_lit("Pegá coordenadas o un link de Google Maps"), s.coords, sizeof(s.coords));
        draw_coords_result(s.coords, false);
        coords_ok = map::parse_lat_lon(s.coords, lat, lon);
        if (s.kind == 2) {
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::SliderInt("##around", &s.around, 50, 1000, tr_lit("calles hasta a %d m de ahí"))) s.around = (s.around + 25) / 50 * 50;
        }
        ImGui::Unindent();
    }
    draw_map_place(s.kind >= 2);
    const auto why = map::invalid_map_folder_reason(s.omsi_root, s.folder);
    ImGui::Spacing();
    if (!why.empty() && s.folder[0] != '\0') ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit(why.c_str()));
    if (!s.create_error.empty()) ImGui::TextColored(theme::rgb(theme::danger), "%s", s.create_error.c_str());
    const bool can = have_tmpl && coords_ok && map_place_ok() && (why.empty() || (s.kind == 3 && !s.folder[0])); // (a line gives the map its name)
    ImGui::BeginDisabled(!can);
    ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent_lo));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::rgb(theme::accent_hi));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::crust));
    if (s.kind >= 2) {
        const char* t = s.kind == 3 ? tr_lit("Elegir la línea") : tr_lit("Ver las calles");
        if (ImGui::Button(t, ImVec2((std::max)(160.f, ImGui::CalcTextSize(t).x + 24.f), 0.f))) {
            s.new_map = false;
            if (s.kind == 3) set_route_import_folder(s.folder), open_route_import();
            else open_place_preview(s.folder, s.friendly, lat, lon, s.around);
        }
    } else if (ImGui::Button(tr_lit("Crear y abrir"), ImVec2(160.f, 0.f))) {
        map::NewMapOptions o;
        o.folder = s.folder;
        o.friendly = s.friendly;
        o.description = s.description;
        o.world_coordinates = (s.kind == 1);
        o.lat = lat;
        o.lon = lon;
        std::string err;
        const auto cfg = map::create_map_from_template(s.omsi_root, o, &err);
        if (cfg.empty()) {
            s.create_error = err;
        } else {
            s.create_error.clear();
            s.request.kind = Request::Kind::OpenMap;
            s.request.global_cfg = cfg;
            s.new_map = false;
            s.browser = false;
            s.folder[0] = s.friendly[0] = s.description[0] = '\0';
        }
    }
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Cancelar"))) s.new_map = false;
    ImGui::End();
}

void draw_coords_window() {
    auto& s = st();
    ImGui::SetNextWindowSize(ImVec2(560.f, 0.f), ImGuiCond_Appearing);
    if (!ImGui::Begin(tr_lit("Coordenadas a WorldCoordinates###feditor_coords"), &s.coords_win,
                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("%s", tr_lit("Pegá una ubicación (lat/lon, grados°minutos'segundos\" o un link de Google Maps) y "
                                    "te digo en qué tile de OMSI cae y en qué posición."));
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##conv", tr_lit("Pegá coordenadas o un link de Google Maps"), s.conv, sizeof(s.conv));
    draw_coords_result(s.conv, true);
    double lat = 0, lon = 0;
    if (map::parse_lat_lon(s.conv, lat, lon)) {
        if (ImGui::Button(tr_lit("Crear un mapa nuevo acá"))) {
            std::snprintf(s.coords, sizeof(s.coords), "%s", s.conv);
            s.kind = 1;
            open_new_map();
        }
    }
    ImGui::End();
}

// Classic map: where on Earth is it? Asked before the first aerial / Google download.
void draw_geo_ref() {
    auto& s = st();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.4f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560.f, 0.f), ImGuiCond_Appearing);
    if (s.geo_focus) {
        ImGui::SetNextWindowFocus();
        s.geo_focus = false;
    }
    if (!ImGui::Begin(tr_lit("¿Dónde está este mapa?###feditor_georef"), &s.geo_win,
                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("%s", tr_lit("Este mapa no tiene coordenadas reales (no es [worldcoordinates]). Para bajar la "
                                    "imagen aérea o el 3D de Google hace falta saber dónde está.\n"
                                    "Pegá las coordenadas del lugar que está ahora en el centro de la cámara (lat/lon, "
                                    "grados°minutos'segundos\" o un link de Google Maps)."));
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint("##geo", tr_lit("Pegá coordenadas o un link de Google Maps"), s.geo, sizeof(s.geo));
    double lat = 0, lon = 0;
    const bool ok = map::parse_lat_lon(s.geo, lat, lon);
    if (s.geo[0] && !ok) ImGui::TextColored(theme::rgb(theme::danger), "%s", tr_lit("No entiendo esas coordenadas"));
    if (ok) ImGui::TextDisabled("%.6f, %.6f", lat, lon);
    ImGui::BeginDisabled(!ok);
    if (ImGui::Button(tr_lit("Guardar ubicación"))) {
        s.request.kind = Request::Kind::SetGeoRef;
        s.request.lat = lat;
        s.request.lon = lon;
        s.request.then = s.geo_then;
        s.geo_win = false;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Cancelar"))) s.geo_win = false;
    ImGui::End();
}

void draw_restore() {
    auto& s = st();
    ImGui::SetNextWindowSize(ImVec2(620.f, 460.f), ImGuiCond_Appearing);
    if (!ImGui::Begin(tr_lit("Puntos de restauración###feditor_restore"), &s.restore, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    if (s.live_map.empty()) {
        ImGui::TextDisabled("%s", tr_lit("Abrí un mapa para ver sus puntos de restauración."));
        ImGui::End();
        return;
    }
    ImGui::TextColored(theme::rgb(theme::muted), "%s", u8(s.live_map.filename()).c_str());
    ImGui::TextWrapped("%s", tr_lit("Cada Ctrl+S guarda un punto (quedan los últimos 10). Solo se copian los archivos que "
                                    "cambiaron, así que ocupan poco, y nada aparece en la lista de mapas de OMSI. "
                                    "Los puntos clave no se borran solos."));
    ImGui::SetNextItemWidth(280.f);
    ImGui::InputTextWithHint("##keyname", tr_lit("Nombre del punto clave (ej. Antes de la avenida)"), s.key_name,
                             sizeof(s.key_name));
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Crear punto clave"))) {
        const std::string name = s.key_name[0] ? s.key_name : tr_lit("Punto clave");
        if (!map::restore_create_point(s.live_map, name, true).empty()) {
            s.status = tr_lit("Punto clave creado con el mapa como está guardado ahora.");
            s.key_name[0] = '\0';
        } else {
            s.status = tr_lit("No se pudo crear el punto clave.");
        }
        refresh_points();
    }
    ImGui::TextDisabled("%s", tr_lit("Guarda el mapa como está en disco: si tenés cambios sin guardar, hacé Ctrl+S antes."));
    if (!s.status.empty()) ImGui::TextColored(theme::rgb(theme::success), "%s", s.status.c_str());
    ImGui::Separator();
    { // the map as it was before its last update
        namespace rg = omsi::routegen;
        static std::optional<rg::PreviousMap> s_before;
        static fs::path s_of;
        static double s_at = -100;
        if (s_of != s.live_map || ImGui::GetTime() - s_at > 10) s_of = s.live_map, s_at = ImGui::GetTime(), s_before = rg::previous_map(s.live_map);
        if (s_before) {
            ImGui::Text("%s %s", tr_lit("Antes de actualizar el mapa:"), s_before->when.c_str());
            ImGui::SameLine();
            ImGui::BeginDisabled(rg::global_job().running());
            if (ImGui::SmallButton((std::string(tr_lit("Volver a esta versión")) + "##before").c_str())) ImGui::OpenPopup("##back");
            ImGui::EndDisabled();
            if (ImGui::BeginPopupModal("##back", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted(tr_lit("¿Volver el mapa a esta versión?"));
                ImGui::TextDisabled("%s", tr_lit("La versión actual queda guardada en su lugar, así que se puede deshacer.\nLos cambios sin guardar del editor se pierden y el mapa se recarga."));
                if (ImGui::Button(tr_lit("Sí, volver"))) {
                    if (const auto e = rg::swap_previous_map(s.live_map); e.empty()) s.request.kind = Request::Kind::Reload;
                    else s.status = e;
                    s_at = -100;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(tr_lit("Cancelar"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::Separator();
        }
    }
    if (s.points.empty()) ImGui::TextDisabled("%s", tr_lit("Todavía no hay puntos: se crean al guardar (Ctrl+S)."));
    if (ImGui::BeginTable("##points", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp,
                          ImVec2(0.f, ImGui::GetContentRegionAvail().y - 30.f))) {
        ImGui::TableSetupColumn(tr_lit("Punto"), ImGuiTableColumnFlags_WidthStretch, 3.f);
        ImGui::TableSetupColumn(tr_lit("Fecha"), ImGuiTableColumnFlags_WidthFixed, 120.f);
        ImGui::TableSetupColumn(tr_lit("Archivos"), ImGuiTableColumnFlags_WidthFixed, 60.f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 190.f);
        ImGui::TableHeadersRow();
        std::string drop;
        for (const auto& p : s.points) {
            ImGui::PushID(p.id.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (p.id == map::kBaselinePointId) ImGui::TextColored(theme::rgb(theme::info), "%s", tr_lit(p.label.c_str()));
            else if (p.key) ImGui::TextColored(theme::rgb(theme::accent), "★ %s", p.label.c_str());
            else ImGui::TextUnformatted(tr_lit(p.label.c_str()));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(fmt_time(p.time).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%d", static_cast<int>(p.files));
            ImGui::TableNextColumn();
            if (ImGui::SmallButton(tr_lit("Volver a esta versión"))) {
                s.pending_restore = p.id;
                ImGui::OpenPopup("##confirm_restore");
            }
            if (p.id != map::kBaselinePointId) {
                ImGui::SameLine();
                if (ImGui::SmallButton(tr_lit("Borrar"))) drop = p.id;
            }
            if (ImGui::BeginPopupModal("##confirm_restore", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted(tr_lit("¿Volver el mapa a esta versión?"));
                ImGui::TextDisabled("%s", tr_lit("Antes se guarda un punto «Antes de restaurar», así que se puede deshacer.\n"
                                                  "Los cambios sin guardar del editor se pierden y el mapa se recarga."));
                if (ImGui::Button(tr_lit("Sí, volver"))) {
                    s.request.kind = Request::Kind::RestorePoint;
                    s.request.point_id = s.pending_restore;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(tr_lit("Cancelar"))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (!drop.empty()) {
            map::restore_delete_point(s.live_map, drop);
            refresh_points();
        }
    }
    ImGui::TextDisabled("%s %s · %s", tr_lit("Espacio usado:"), fmt_bytes(map::restore_store_bytes(s.live_map)).c_str(),
                        u8(map::restore_store_dir(s.live_map)).c_str());
    ImGui::End();
}

} // namespace

void set_context(const fs::path& omsi_root, const fs::path& live_map_dir) {
    st().omsi_root = omsi_root;
    if (st().other_root == omsi_root) st().other_root.clear(); // (the editor is in it now)
    st().live_map = live_map_dir;
}

void open_browser() {
    st().browser = true;
    st().browser_focus = true;
    refresh_maps();
}
bool browser_is_open() { return st().browser; }
void refresh_browser() { refresh_maps(); }
bool take_settings_request() { return std::exchange(st().ask_settings, false); }
void keep_browser_behind(bool on) { st().behind = on; }
void open_new_map() {
    st().new_map = true;
    st().new_map_focus = true;
    st().create_error.clear();
}
void open_coords() { st().coords_win = true; }
void open_geo_ref(int then) {
    st().geo_win = true;
    st().geo_focus = true;
    st().geo_then = then;
}
void set_geo_redo(int then) { st().geo_redo = then; }
bool take_geo_redo(int then) {
    if (then == 0 || st().geo_redo != then) return false;
    st().geo_redo = 0;
    return true;
}
void open_restore_points() {
    st().restore = true;
    st().status.clear();
    refresh_points();
}

fs::path omsi_root_for_merge() { return st().omsi_root; }
fs::path live_map_dir() { return st().live_map; }
fs::path maps_folder() { return maps_root() / "maps"; }
void request_set_bus(const std::string& bus) {
    st().request.kind = Request::Kind::SetBus;
    st().request.bus = bus;
}
void request_set_traffic(const std::string& map, const std::string& depot) {
    st().request.kind = Request::Kind::SetTraffic;
    st().request.ai_map = map, st().request.ai_depot = depot;
}
void request_reload_map() { st().request.kind = Request::Kind::Reload; }
void request_open_map(const fs::path& global_cfg) {
    st().request.kind = Request::Kind::OpenMap;
    st().request.global_cfg = global_cfg;
    st().browser = false;
}

void draw() {
    auto& s = st();
    if (merge_is_open()) {
        draw_merge(); // full screen, on top of everything else
        return;
    }
    if (s.browser) draw_browser();
    if (s.new_map) draw_new_map();
    if (route_preview_is_open()) draw_route_preview();
    else draw_route_import();
    if (s.coords_win) draw_coords_window();
    if (s.geo_win) draw_geo_ref();
    if (s.restore) draw_restore();
    draw_hof_window();
    draw_delete_tiles();
    draw_disk_window();
    draw_map_move();
    draw_cleaner_window();
    draw_proton_window();
    draw_send_log_window();
    draw_workshop_window();
}

Request take_request() {
    Request r = st().request;
    st().request = {};
    return r;
}

void set_status(const std::string& utf8) {
    st().status = utf8;
    refresh_points();
}

} // namespace omsi::ui::map_hub
