#include "ui/own_object_window.hpp"

#include "imgui.h"
#include "omsi/o3d_writer.hpp"
#include "omsi/utf8_win32.hpp"
#include "routegen/art.hpp"
#include "ui/i18n.hpp"
#include "ui/map_editor_imgui_panel.hpp"

#include <windows.h>
#include <shobjidl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <optional>

namespace omsi::ui::own_object {

using i18n::tr_lit;
namespace fs = std::filesystem;
namespace rg = omsi::routegen;

namespace {

constexpr const char* kFolder = "Feditor_propios";

// OMSI reads file names in the PC's old code page: only plain letters go into them.
std::string plain(const std::string& s) {
    static const std::pair<const char*, char> k[] = {{"á", 'a'}, {"é", 'e'}, {"í", 'i'}, {"ó", 'o'}, {"ú", 'u'}, {"ü", 'u'}, {"ñ", 'n'}, {"ç", 'c'}, {"ã", 'a'}, {"ö", 'o'}, {"ä", 'a'}, {"à", 'a'}, {"è", 'e'}, {"ő", 'o'}, {"ű", 'u'}};
    std::string o;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 128) {
            o += std::isalnum(c) || c == '-' ? static_cast<char>(c) : '_';
            ++i;
            continue;
        }
        char to = 0;
        for (const auto& [from, t] : k)
            if (s.compare(i, 2, from) == 0) to = t;
        if (to) o += to;
        for (++i; i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80;) ++i;
    }
    while (!o.empty() && o.back() == '_') o.pop_back();
    if (o.size() > 60) o.resize(60);
    return o;
}

// The picture with sides that are powers of two (as OMSI and the .dds want them), each new pixel the mean of what it covers.
rg::Image squared(const rg::Image& in, int most = 1024) {
    const auto side = [&](int n) {
        int k = 64;
        while (k < most && k * 3 / 2 < n) k *= 2;
        return k;
    };
    rg::Image o;
    o.w = side(in.w), o.h = side(in.h);
    o.bgr.resize(static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h) * 3);
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x) {
            const int x0 = static_cast<int>(static_cast<long long>(x) * in.w / o.w), x1 = (std::max)(x0 + 1, static_cast<int>(static_cast<long long>(x + 1) * in.w / o.w));
            const int y0 = static_cast<int>(static_cast<long long>(y) * in.h / o.h), y1 = (std::max)(y0 + 1, static_cast<int>(static_cast<long long>(y + 1) * in.h / o.h));
            long long sum[3]{};
            for (int v = y0; v < y1; ++v)
                for (int u = x0; u < x1; ++u)
                    for (int c = 0; c < 3; ++c) sum[c] += in.bgr[(static_cast<std::size_t>(v) * static_cast<std::size_t>(in.w) + static_cast<std::size_t>(u)) * 3 + static_cast<std::size_t>(c)];
            const long long n = static_cast<long long>(x1 - x0) * (y1 - y0);
            for (int c = 0; c < 3; ++c) o.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w) + static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(sum[c] / n);
        }
    return o;
}

// Rows of tiles (32 cm high, a sheet is 2 m), or the grey of a panel's back.
rg::Image drawn(bool tiles) {
    rg::Image o;
    o.w = o.h = 64;
    o.bgr.resize(64 * 64 * 3);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            const int row = y / 11, in = y % 11, across = (x + (row % 2) * 5) % 10;
            const float k = tiles ? (in > 8 ? 0.62f : 0.86f + 0.02f * static_cast<float>(in)) * (across == 0 ? 0.8f : 1.f) : 1.f - 0.04f * static_cast<float>((x * 7 + y * 13) % 5);
            const float c[3] = {tiles ? 66.f : 128.f, tiles ? 84.f : 126.f, tiles ? 158.f : 124.f}; // b g r
            for (int i = 0; i < 3; ++i) o.bgr[static_cast<std::size_t>((y * 64 + x) * 3 + i)] = static_cast<std::uint8_t>((std::clamp)(c[i] * k, 0.f, 255.f));
        }
    return o;
}

struct P {
    float x, y, z;
};
struct Maker {
    o3d::WritableMesh m;
    int material(const std::string& tex) {
        for (std::size_t i = 0; i < m.materials.size(); ++i)
            if (m.materials[i].texture == tex) return static_cast<int>(i);
        o3d::Material mt;
        for (int i = 0; i < 4; ++i) mt.fixed.diffuse[i] = 1.f;
        mt.texture = tex;
        m.materials.push_back(mt);
        return static_cast<int>(m.materials.size()) - 1;
    }
    // Counter-clockwise from outside, from the lower left; uv: how often the picture goes across and up. Three points: d == c.
    void face(P a, P b, P c, P d, int mat, std::array<float, 8> uv = {0, 1, 1, 1, 1, 0, 0, 0}) {
        const P p[4] = {a, b, c, d};
        const float ux = c.x - a.x, uy = c.y - a.y, uz = c.z - a.z, vx = d.x - b.x, vy = d.y - b.y, vz = d.z - b.z;
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        const float l = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (l < 1e-6f) return;
        nx /= l, ny /= l, nz /= l;
        const auto at = static_cast<std::uint32_t>(m.vertices.size());
        for (int i = 0; i < 4; ++i) m.vertices.push_back({{p[i].x, p[i].y, p[i].z}, {nx, ny, nz}, {uv[static_cast<std::size_t>(i) * 2], uv[static_cast<std::size_t>(i) * 2 + 1]}});
        m.triangles.push_back({at, at + 1, at + 2, static_cast<std::uint16_t>(mat)});
        if (std::fabs(c.x - d.x) + std::fabs(c.y - d.y) + std::fabs(c.z - d.z) > 1e-4f) m.triangles.push_back({at, at + 2, at + 3, static_cast<std::uint16_t>(mat)});
    }
    void box(float x0, float x1, float y0, float y1, float z0, float z1, int front, int back, int sides, int top) {
        face({x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}, front);
        face({x1, y1, z0}, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, back);
        face({x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, sides);
        face({x0, y1, z0}, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, sides);
        if (top >= 0) face({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, top, {0, (y1 - y0) / 2, (x1 - x0) / 2, (y1 - y0) / 2, (x1 - x0) / 2, 0, 0, 0});
    }
};

std::optional<fs::path> ask_picture() {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::optional<fs::path> out;
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
        const COMDLG_FILTERSPEC f[] = {{L"JPG, PNG, BMP, TIF, WEBP", L"*.jpg;*.jpeg;*.png;*.bmp;*.tif;*.tiff;*.webp"}};
        d->SetFileTypes(1, f);
        DWORD o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR);
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->Show(GetActiveWindow())) && SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) out = fs::path(p), CoTaskMemFree(p);
            it->Release();
        }
        d->Release();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return out;
}

} // namespace

fs::path write(const fs::path& omsi_root, const Spec& s, std::string& why) {
    const std::string stem = plain(s.name);
    if (stem.empty()) return why = tr_lit("Ponele un nombre."), fs::path{};
    if (s.front.empty()) return why = tr_lit("Elegí la foto del frente."), fs::path{};
    const fs::path dir = omsi_root / "Sceneryobjects" / kFolder;
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    fs::create_directories(dir / "texture", ec);
    if (!fs::is_directory(dir / "texture", ec)) return why = tr_lit("No se pudo escribir en la carpeta de OMSI."), fs::path{};
    const auto picture = [&](const fs::path& from, const char* what) -> std::string {
        const rg::Image im = rg::load_image(from);
        const std::string n = stem + "_" + what + ".dds";
        if (!im.ok()) return why = tr_lit("No se pudo leer la foto: ") + path_text(from.filename()), std::string{};
        if (!rg::save_dds(dir / "texture" / n, squared(im))) return why = tr_lit("No se pudo escribir en la carpeta de OMSI."), std::string{};
        return n;
    };
    const auto own = [&](const char* n, bool tiles) -> std::string {
        if (!fs::exists(dir / "texture" / n, ec)) (void)rg::save_dds(dir / "texture" / n, drawn(tiles));
        return n;
    };
    const std::string front = picture(s.front, "f");
    if (front.empty()) return {};
    std::string back = s.shape ? own("feditor_gris.dds", false) : front, sides, top;
    if (!s.back.empty() && (back = picture(s.back, "b")).empty()) return {};
    sides = s.shape ? own("feditor_gris.dds", false) : front;
    if (!s.shape && !s.sides.empty() && (sides = picture(s.sides, "l")).empty()) return {};
    Maker k;
    const float w = (std::clamp)(s.w, 0.2f, 300.f) * 0.5f, h = (std::clamp)(s.h, 0.2f, 300.f);
    if (s.shape) {
        const float z0 = s.shape == 1 ? 2.2f : 0.f, t = 0.05f;
        const int grey = k.material(own("feditor_gris.dds", false));
        k.box(-w, w, -t, t, z0, z0 + h, k.material(front), k.material(back), grey, grey);
        if (z0 > 0) {
            k.face({-w, t, z0}, {w, t, z0}, {w, -t, z0}, {-w, -t, z0}, grey);
            const float at = w > 0.6f ? w - 0.25f : 0.f;
            for (const float x : {-at, at}) {
                k.box(x - 0.05f, x + 0.05f, t, t + 0.1f, 0.f, z0 + h * 0.8f, grey, grey, grey, grey);
                if (at <= 0.f) break;
            }
        }
    } else {
        if (!s.top.empty()) { if ((top = picture(s.top, "t")).empty()) return {}; }
        else top = own(s.roof ? "feditor_tejas.dds" : "feditor_gris.dds", s.roof != 0);
        const bool whole = !s.top.empty(); // (their own picture once over all of it, the drawn ones by the metre)
        const float d = (std::clamp)(s.d, 0.2f, 300.f) * 0.5f, r = s.roof ? (std::clamp)(s.roof_h, 0.2f, 40.f) : 0.f;
        const int f = k.material(front), b = k.material(back), l = k.material(sides), t = k.material(top);
        k.box(-w, w, -d, d, 0.f, h, f, b, l, -1);
        const auto over = [&](float across, float up) -> std::array<float, 8> {
            const float u = whole ? 1.f : across / 2.f, v = whole ? 1.f : up / 2.f;
            return {0, v, u, v, u, 0, 0, 0};
        };
        if (!s.roof) k.face({-w, -d, h}, {w, -d, h}, {w, d, h}, {-w, d, h}, t, over(w * 2, d * 2));
        else { // the ridge along the front, the eaves 30 cm out
            const float e = 0.3f, drop = r * e / d, slope = std::sqrt((d + e) * (d + e) + (r + drop) * (r + drop));
            k.face({-w - e, -d - e, h - drop}, {w + e, -d - e, h - drop}, {w + e, 0, h + r}, {-w - e, 0, h + r}, t, over((w + e) * 2, slope));
            k.face({w + e, d + e, h - drop}, {-w - e, d + e, h - drop}, {-w - e, 0, h + r}, {w + e, 0, h + r}, t, over((w + e) * 2, slope));
            // (the gables carry on the wall's top edge)
            k.face({w, -d, h}, {w, d, h}, {w, 0, h + r}, {w, 0, h + r}, l, {0, 0.12f, 1, 0.12f, 0.5f, 0, 0.5f, 0});
            k.face({-w, d, h}, {-w, -d, h}, {-w, 0, h + r}, {-w, 0, h + r}, l, {0, 0.12f, 1, 0.12f, 0.5f, 0, 0.5f, 0});
        }
    }
    k.m.z_up = true;
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), k.m)) return why = tr_lit("No se pudo escribir en la carpeta de OMSI."), fs::path{};
    const fs::path sco = dir / (stem + ".sco");
    std::ofstream o(sco, std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\n" << kFolder << "\n\n[mesh]\n" << stem << ".o3d\n\n[collision_mesh]\n" << stem << ".o3d\n\n[fixed]\n\n";
    o.flush();
    if (!o) return why = tr_lit("No se pudo escribir en la carpeta de OMSI."), fs::path{};
    return sco;
}

bool& window_open() {
    static bool open = false;
    return open;
}

bool draw(const fs::path& omsi_root, fs::path& sco) {
    if (!window_open()) return false;
    static Spec s;
    static char name[96] = "";
    static std::string said;
    static fs::path done;
    bool put = false;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + 60.f), ImGuiCond_Appearing, ImVec2(0.5f, 0.f));
    ImGui::SetNextWindowSize(ImVec2(500.f, 0.f), ImGuiCond_Appearing);
    if (ImGui::Begin((std::string(tr_lit("Crear un objeto con tus fotos")) + "###feditor_own_object").c_str(), &window_open(), ImGuiWindowFlags_NoCollapse)) {
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextDisabled("%s", tr_lit("Con una foto derecha del frente alcanza. Usá fotos tuyas o de uso libre: las de Google no se pueden copiar."));
        ImGui::PopTextWrapPos();
        ImGui::SetNextItemWidth(260.f);
        ImGui::InputText(tr_lit("Nombre"), name, sizeof(name));
        ImGui::SetNextItemWidth(260.f);
        const char* shapes[] = {tr_lit("Edificio"), tr_lit("Cartel con postes"), tr_lit("Cartel sin postes")};
        ImGui::Combo(tr_lit("Forma"), &s.shape, shapes, 3);
        const auto metres = [](const char* what, float& v) {
            ImGui::SetNextItemWidth(260.f);
            ImGui::DragFloat(what, &v, 0.05f, 0.2f, 300.f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
        };
        metres(tr_lit("Ancho del frente"), s.w);
        if (!s.shape) metres(tr_lit("Fondo"), s.d);
        metres(tr_lit("Alto"), s.h);
        if (!s.shape) {
            const char* roofs[] = {tr_lit("Techo plano"), tr_lit("Techo a dos aguas")};
            ImGui::SetNextItemWidth(260.f);
            ImGui::Combo(tr_lit("Techo"), &s.roof, roofs, 2);
            if (s.roof) metres(tr_lit("Alto del techo"), s.roof_h);
        }
        ImGui::SeparatorText(tr_lit("Fotos"));
        const auto photo = [&](const char* what, fs::path& p) {
            ImGui::PushID(what);
            if (ImGui::Button(what, ImVec2(130.f, 0.f)))
                if (auto got = ask_picture()) p = *got;
            ImGui::SameLine();
            if (p.empty()) ImGui::TextDisabled("%s", tr_lit("sin foto"));
            else {
                if (ImGui::SmallButton("x")) p.clear();
                ImGui::SameLine();
                ImGui::TextUnformatted(path_text(p.filename()).c_str());
            }
            ImGui::PopID();
        };
        photo(tr_lit("Frente..."), s.front);
        photo(tr_lit("Atrás..."), s.back);
        if (!s.shape) photo(tr_lit("Costados..."), s.sides), photo(tr_lit("Techo..."), s.top);
        ImGui::Spacing();
        s.name = name;
        const std::string stem = plain(s.name);
        std::error_code ec;
        const bool there = !stem.empty() && fs::exists(omsi_root / "Sceneryobjects" / kFolder / (stem + ".sco"), ec);
        if (ImGui::Button(there ? tr_lit("Guardar encima y colocar") : tr_lit("Crear y colocar"), ImVec2(-1.f, 30.f))) {
            said.clear();
            done = write(omsi_root, s, said);
            if (!done.empty()) sco = done, put = true, said = tr_lit("Listo: hacé clic en el mapa para ponerlo. Queda en Sceneryobjects\\Feditor_propios.");
        }
        if (!said.empty()) {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextUnformatted(said.c_str());
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::End();
    return put;
}

} // namespace omsi::ui::own_object
