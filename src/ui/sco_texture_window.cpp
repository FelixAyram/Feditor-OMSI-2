#include "ui/sco_texture_window.hpp"

#include "imgui.h"
#include "omsi/path_utf8.hpp"
#include "omsi/sco_texture_tools.hpp"
#include "ui/i18n.hpp"
#include "ui/map_editor_imgui_panel.hpp"

#include <windows.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace omsi::ui {

using i18n::tr_lit;
namespace fs = std::filesystem;
namespace st = omsi::sco_texture;

namespace {

constexpr const char* kEditedFolder = "Feditor_texturas";
constexpr const char* kBakedFolder = "Feditor_horneados";

std::optional<fs::path> ask_picture(HWND owner) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::optional<fs::path> out;
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
        const COMDLG_FILTERSPEC kinds[] = {{L"PNG, JPG, BMP, TGA, DDS", L"*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.dds"}};
        d->SetFileTypes(1, kinds);
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->Show(owner)) && SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                out = fs::path(p);
                CoTaskMemFree(p);
            }
            it->Release();
        }
        d->Release();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return out;
}

// One thing at a time, away from the picture.
class Hand {
public:
    ~Hand() {
        if (th_.joinable()) th_.join();
    }
    [[nodiscard]] bool busy() const { return busy_; }
    template <class Fn>
    void go(Fn fn) {
        if (th_.joinable()) th_.join();
        busy_ = true;
        th_ = std::thread([this, fn = std::move(fn)] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            try {
                fn();
            } catch (...) { // (a file that breaks half way: as if it could not be read)
            }
            busy_ = false;
        });
    }

private:
    std::thread th_;
    std::atomic<bool> busy_{false};
};

struct One { // a texture of the object being changed
    st::Edit edit;
    int rev = 0;
};
using ObjectPtr = std::shared_ptr<const st::Object>;

struct Painted { // only the painter's: turning the object round does not paint its textures again
    ObjectPtr of;
    std::map<fs::path, std::pair<int, st::PicturePtr>> made;
    std::vector<std::pair<fs::path, int>> dressed;
    st::Scene scene;
};
struct Shown { // what the worker leaves for the window
    std::vector<std::uint32_t> view, flat;
    int vw = 0, vh = 0, fw = 0, fh = 0;
    bool fresh = false;
};

struct State {
    // the object
    ObjectPtr object;
    fs::path asked;                        // being read
    std::vector<fs::path> textures;        // its own
    std::map<fs::path, One> edits;         // by texture
    int current = 0;                       // of textures
    int layer = -1;                        // the sticker chosen
    bool wires = true, picking = false;    // the faces drawn over the texture; the next click takes its colour
    float yaw = 35.f, pitch = 18.f, zoom = 1.f;
    int rev = 1;                           // of every change that shows
    int drawn = -1;                        // the one the worker has
    char name[64]{}, words[96]{};
    bool every = false;
    std::vector<std::pair<ImVec2, ImVec2>> lines; // the faces' edges, 0..1
    std::pair<fs::path, int> lines_of;
    // the bake
    char bake_name[64] = "horneado";
    int largest = 2; // 1024, 2048, 4096
    bool cut = true, bake_every = false, put = true;
    std::vector<fs::path> out_of_it; // textures left out by hand
    std::optional<st::BakeOut> result;
    std::vector<fs::path> result_of; // the objects it is about
    bool written = false;
    st::Progress progress;
    // work
    std::mutex mu;
    ObjectPtr read;                        // (under mu, as what follows)
    std::optional<st::Saved> saved;
    std::optional<st::BakeOut> baked;
    Shown shown;
    Painted painted;
    fs::path saved_from;
    st::Pictures tiny{48u << 20, 512}, full{160u << 20};
    Hand reader, painter, saver;           // (last: they stop before what they use goes away)
    ~State() { progress.stop = true; }     // (closing the program does not wait for a whole bake)
};

std::uint32_t pack(const std::uint8_t* c, int x, int y) { // its holes over a grey check
    const float a = static_cast<float>(c[3]) / 255.f, b = ((x >> 3) + (y >> 3)) & 1 ? 92.f : 70.f;
    const auto k = [&](int i) { return static_cast<std::uint32_t>(static_cast<float>(c[i]) * a + b * (1.f - a)); };
    return 0xFF000000u | k(2) << 16 | k(1) << 8 | k(0);
}
std::vector<std::uint32_t> packed(const st::Picture& p) {
    std::vector<std::uint32_t> o(static_cast<std::size_t>(p.w) * static_cast<std::size_t>(p.h));
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) o[static_cast<std::size_t>(y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(x)] = pack(&p.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(x)) * 4], x, y);
    return o;
}

void tip_folder(const char* folder) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%sSceneryobjects\\%s", tr_lit("Los originales no se tocan: las copias van a "), folder);
}

void take_object(State& s, ObjectPtr o) {
    s.object = std::move(o);
    s.textures = s.object->textures();
    s.edits.clear();
    s.current = 0, s.layer = -1, s.picking = false, s.lines_of = {};
    s.yaw = 35.f, s.pitch = 18.f, s.zoom = 1.f;
    ++s.rev;
    // the one on most of it first
    std::map<fs::path, std::size_t> faces;
    for (const auto& m : s.object->meshes)
        for (const auto& t : m.t) ++faces[m.slots[t.material].texture];
    std::stable_sort(s.textures.begin(), s.textures.end(), [&](const fs::path& a, const fs::path& b) { return faces[a] > faces[b]; });
    std::string name = st::plain_name(path_utf8(s.object->sco.stem())); // <name>_tex; of a copy, its original's
    if (const auto p = name.rfind("_tex"); p != std::string::npos && p > 0 && name.find_first_not_of("_0123456789", p + 4) == std::string::npos) name.resize(p);
    std::snprintf(s.name, sizeof(s.name), "%s_tex", name.c_str());
}

// The object and the texture as they stand, painted by a worker; the newest change waits its turn.
void paint(State& s, int vw, int vh) {
    if (!s.object || s.textures.empty() || s.painter.busy() || s.drawn == s.rev) return;
    s.drawn = s.rev;
    std::vector<std::pair<fs::path, One>> edits;
    for (const auto& e : s.edits)
        if (e.second.edit.any()) edits.push_back(e);
    s.painter.go([&s, o = s.object, edits = std::move(edits), tex = s.textures[static_cast<std::size_t>(s.current)], yaw = s.yaw, pitch = s.pitch, zoom = s.zoom, vw, vh] {
        Painted& k = s.painted;
        if (k.of != o) k.made.clear(), k.of = o, k.dressed.assign(1, {fs::path{}, -1});
        std::vector<st::Dress> dress;
        std::vector<std::pair<fs::path, int>> now;
        for (const auto& [t, e] : edits) {
            auto& m = k.made[t];
            if (!m.second || m.first != e.rev) {
                const auto was = s.tiny.get(t);
                m = {e.rev, was ? std::make_shared<st::Picture>(st::apply(*was, e.edit, s.tiny, 512)) : nullptr};
            }
            dress.push_back({t, m.second, e.edit.place});
            now.emplace_back(t, e.rev);
        }
        if (now != k.dressed) k.scene = st::scene_of(*o, s.tiny, dress), k.dressed = now;
        const st::Picture v = st::look(k.scene, yaw, pitch, zoom, vw, vh, 2);
        st::PicturePtr flat = s.tiny.get(tex);
        for (const auto& d : dress)
            if (d.texture == tex && d.picture) flat = d.picture;
        Shown out;
        out.view = packed(v), out.vw = v.w, out.vh = v.h;
        if (flat) out.flat = packed(*flat), out.fw = flat->w, out.fh = flat->h;
        out.fresh = true;
        std::lock_guard<std::mutex> lk(s.mu);
        s.shown = std::move(out);
    });
}

void faces_of_texture(State& s, const fs::path& tex) { // where the object uses it
    s.lines.clear();
    std::size_t n = 0;
    for (const auto& m : s.object->meshes)
        for (const auto& t : m.t) {
            if (m.slots[t.material].texture != tex) continue;
            if (++n > 1200) return;
            ImVec2 p[3];
            const std::uint32_t ix[3] = {t.i0, t.i1, t.i2};
            float u0 = FLT_MAX, v0 = FLT_MAX;
            for (int k = 0; k < 3; ++k) {
                p[k] = ImVec2(m.v[ix[k]].uv[0], m.v[ix[k]].uv[1]);
                if (const auto it = s.edits.find(tex); it != s.edits.end()) it->second.edit.place.apply(p[k].x, p[k].y);
                u0 = (std::min)(u0, p[k].x), v0 = (std::min)(v0, p[k].y);
            }
            if (!std::isfinite(u0) || !std::isfinite(v0)) continue;
            for (auto& q : p) q.x -= std::floor(u0 + 0.01f), q.y -= std::floor(v0 + 0.01f);
            for (int k = 0; k < 3; ++k) s.lines.emplace_back(p[k], p[(k + 1) % 3]);
        }
}

// ---- "Textura" ----

void draw_views(State& s, const fs::path& tex, One& one, bool& changed) {
    Shown now;
    bool fresh = false;
    {
        std::lock_guard<std::mutex> lk(s.mu);
        if (s.shown.fresh) std::swap(now, s.shown), s.shown.fresh = false, fresh = true;
    }
    static int fw = 1, fh = 1;
    if (fresh && now.fw > 0) fw = now.fw, fh = now.fh;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const float w = ImGui::GetContentRegionAvail().x, h = w * 0.72f;
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##ver", ImVec2(w, h));
    if (ImGui::IsItemActive() && (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f)) {
        s.yaw += io.MouseDelta.x * 0.6f, s.pitch = (std::clamp)(s.pitch + io.MouseDelta.y * 0.5f, -80.f, 85.f);
        ++s.rev;
    }
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.f) s.zoom = (std::clamp)(s.zoom * std::pow(1.15f, io.MouseWheel), 0.5f, 12.f), ++s.rev;
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", tr_lit("Arrastrá para girarlo; la rueda acerca."));
    draw_memory_picture(0, fresh && now.vw > 0 ? now.view.data() : nullptr, now.vw, now.vh, p.x, p.y, p.x + w, p.y + h);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(0, 0, 0, 120));

    // the texture itself, the faces that use it and the stickers' frames
    const float k = (std::min)(w / static_cast<float>(fw), (std::max)(120.f, ImGui::GetContentRegionAvail().y - 34.f) / static_cast<float>(fh));
    const ImVec2 z(static_cast<float>(fw) * k, static_cast<float>(fh) * k);
    p = ImGui::GetCursorScreenPos();
    p.x += (w - z.x) * 0.5f;
    ImGui::SetCursorScreenPos(p);
    ImGui::InvisibleButton("##textura", z);
    const ImVec2 q(p.x + z.x, p.y + z.y);
    draw_memory_picture(1, fresh && now.fw > 0 ? now.flat.data() : nullptr, now.fw, now.fh, p.x, p.y, q.x, q.y);
    dl->PushClipRect(p, q, true);
    if (s.wires) {
        if (s.lines_of != std::pair{tex, one.rev}) faces_of_texture(s, tex), s.lines_of = {tex, one.rev};
        for (const auto& [a, b] : s.lines) dl->AddLine(ImVec2(p.x + a.x * z.x, p.y + a.y * z.y), ImVec2(p.x + b.x * z.x, p.y + b.y * z.y), IM_COL32(255, 235, 60, 90));
    }
    for (std::size_t i = 0; i < one.edit.layers.size(); ++i) {
        const auto& l = one.edit.layers[i];
        const bool on = static_cast<int>(i) == s.layer;
        const ImVec2 c(p.x + l.x * z.x, p.y + l.y * z.y);
        dl->AddCircle(c, on ? 7.f : 5.f, on ? IM_COL32(80, 200, 255, 255) : IM_COL32(255, 255, 255, 170), 0, 2.f);
        if (on) dl->AddLine(ImVec2(c.x - l.size * z.x * 0.5f, c.y), ImVec2(c.x + l.size * z.x * 0.5f, c.y), IM_COL32(80, 200, 255, 160), 1.5f);
    }
    dl->PopClipRect();
    const float mu = (io.MousePos.x - p.x) / z.x, mv = (io.MousePos.y - p.y) / z.y;
    if (s.picking && ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            if (const auto pic = s.tiny.get(tex)) {
                const int x = (std::clamp)(static_cast<int>(mu * static_cast<float>(pic->w)), 0, pic->w - 1), y = (std::clamp)(static_cast<int>(mv * static_cast<float>(pic->h)), 0, pic->h - 1);
                for (int c = 0; c < 3; ++c) one.edit.only_colour[c] = static_cast<float>(pic->rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(pic->w) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)]) / 255.f;
                s.picking = false, changed = true;
            }
    } else if (ImGui::IsItemActive() && s.layer >= 0 && s.layer < static_cast<int>(one.edit.layers.size())) {
        auto& l = one.edit.layers[static_cast<std::size_t>(s.layer)];
        const float x = (std::clamp)(mu, 0.f, 1.f), y = (std::clamp)(mv, 0.f, 1.f);
        if (x != l.x || y != l.y) l.x = x, l.y = y, changed = true;
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x - (w - z.x) * 0.5f, q.y + 4.f));
    ImGui::Checkbox(tr_lit("Mostrar qué parte usa el objeto"), &s.wires);
}

void draw_layers(State& s, const ScoTextureWindowIn& in, One& one, bool& changed) {
    auto& ls = one.edit.layers;
    if (ImGui::Button(tr_lit("Agregar imagen…")))
        if (const auto f = ask_picture(static_cast<HWND>(in.owner))) {
            ls.push_back({}), ls.back().file = *f, s.layer = static_cast<int>(ls.size()) - 1, changed = true;
        }
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Agregar texto"))) ls.push_back({}), ls.back().text = tr_lit("Texto"), s.layer = static_cast<int>(ls.size()) - 1, changed = true;
    for (std::size_t i = 0; i < ls.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const std::string label = (ls[i].text.empty() ? path_utf8(ls[i].file.filename()) : "\"" + ls[i].text + "\"") + "##capa";
        if (ImGui::Selectable(label.c_str(), s.layer == static_cast<int>(i))) s.layer = static_cast<int>(i);
        ImGui::PopID();
    }
    if (s.layer < 0 || s.layer >= static_cast<int>(ls.size())) return;
    auto& l = ls[static_cast<std::size_t>(s.layer)];
    ImGui::TextDisabled("%s", tr_lit("Arrastralo sobre la textura para ubicarlo."));
    if (!l.text.empty() || l.file.empty()) {
        std::snprintf(s.words, sizeof(s.words), "%s", l.text.c_str());
        if (ImGui::InputText(tr_lit("Texto"), s.words, sizeof(s.words))) l.text = s.words, changed = true;
        changed |= ImGui::ColorEdit3(tr_lit("Color"), l.colour, ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine();
        changed |= ImGui::Checkbox(tr_lit("Negrita"), &l.bold);
    }
    changed |= ImGui::SliderFloat(tr_lit("Ancho"), &l.size, 0.02f, 1.5f, "%.2f");
    changed |= ImGui::SliderFloat(tr_lit("Girar"), &l.turn, -180.f, 180.f, "%.0f°");
    changed |= ImGui::SliderFloat(tr_lit("Opacidad"), &l.opacity, 0.f, 1.f, "%.2f");
    const char* modes[] = {tr_lit("Encima"), tr_lit("Oscurece (como pintado)"), tr_lit("Ilumina")};
    changed |= ImGui::Combo(tr_lit("Mezcla"), &l.mode, modes, 3);
    if (ImGui::Button(tr_lit("Quitar"))) ls.erase(ls.begin() + s.layer), s.layer = static_cast<int>(ls.size()) - 1, changed = true;
}

void draw_controls(State& s, const ScoTextureWindowIn& in, const fs::path& tex, One& one, bool& changed) {
    st::Edit& e = one.edit;
    ImGui::PushItemWidth(-170.f); // (the longest label, in German)
    ImGui::SeparatorText(tr_lit("Reemplazo"));
    if (ImGui::Button(tr_lit("Usar otra imagen…")))
        if (const auto f = ask_picture(static_cast<HWND>(in.owner))) e.replace = *f, changed = true;
    if (!e.replace.empty()) {
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Volver a como estaba"))) e.replace.clear(), changed = true;
        ImGui::TextDisabled("%s", path_utf8(e.replace.filename()).c_str());
        changed |= ImGui::Checkbox(tr_lit("Con los huecos y vidrios de la original"), &e.keep_alpha);
    }
    changed |= ImGui::Checkbox(tr_lit("Sin las luces de noche que tenía"), &e.drop_night);

    ImGui::SeparatorText(tr_lit("Tono"));
    changed |= ImGui::SliderFloat(tr_lit("Matiz"), &e.hue, -180.f, 180.f, "%.0f°");
    changed |= ImGui::SliderFloat(tr_lit("Saturación"), &e.saturation, 0.f, 2.f, "%.2f");
    changed |= ImGui::SliderFloat(tr_lit("Brillo"), &e.light, -1.f, 1.f, "%.2f");
    changed |= ImGui::SliderFloat(tr_lit("Contraste"), &e.contrast, 0.f, 2.f, "%.2f");
    changed |= ImGui::SliderFloat(tr_lit("Pintar de este color"), &e.tint_amount, 0.f, 1.f, "%.2f");
    changed |= ImGui::ColorEdit3("##pintura", e.tint, ImGuiColorEditFlags_NoInputs);
    ImGui::SameLine();
    changed |= ImGui::Checkbox(tr_lit("Sólo donde se parece a"), &e.only);
    if (e.only) {
        ImGui::SameLine();
        changed |= ImGui::ColorEdit3("##parecido", e.only_colour, ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine();
        if (ImGui::Button(s.picking ? tr_lit("Hacé clic en la textura") : tr_lit("Tomar"))) s.picking = !s.picking;
        changed |= ImGui::SliderFloat(tr_lit("Cuánto se parece"), &e.only_range, 0.02f, 0.6f, "%.2f");
    }

    ImGui::SeparatorText(tr_lit("Detalles"));
    changed |= ImGui::SliderFloat(tr_lit("Nitidez"), &e.sharpen, 0.f, 1.f, "%.2f");
    changed |= ImGui::SliderFloat(tr_lit("Grano"), &e.grain, 0.f, 1.f, "%.2f");
    changed |= ImGui::SliderFloat(tr_lit("Suciedad"), &e.dirt, 0.f, 1.f, "%.2f");
    int more = e.enlarge == 4 ? 2 : e.enlarge == 2 ? 1 : 0;
    const char* sizes[] = {tr_lit("La que tiene"), tr_lit("El doble"), tr_lit("Cuatro veces")};
    if (ImGui::Combo(tr_lit("Resolución"), &more, sizes, 3)) e.enlarge = more == 2 ? 4 : more + 1, changed = true;

    ImGui::SeparatorText(tr_lit("Carteles y dibujos"));
    draw_layers(s, in, one, changed);

    ImGui::SeparatorText(tr_lit("Posición sobre las caras"));
    changed |= ImGui::SliderFloat(tr_lit("Mover a lo ancho"), &e.place.u, -1.f, 1.f, "%.3f");
    changed |= ImGui::SliderFloat(tr_lit("Mover a lo alto"), &e.place.v, -1.f, 1.f, "%.3f");
    const bool whole = s.object->writes_all(tex);
    ImGui::PushID("cara"); // (the stickers turn too)
    ImGui::BeginDisabled(!whole);
    changed |= ImGui::SliderFloat(tr_lit("Tamaño"), &e.place.size, 0.1f, 10.f, "%.2f", ImGuiSliderFlags_Logarithmic);
    changed |= ImGui::SliderFloat(tr_lit("Girar"), &e.place.turn, -180.f, 180.f, "%.0f°");
    changed |= ImGui::Checkbox(tr_lit("Espejo horizontal"), &e.place.flip_u);
    ImGui::SameLine();
    changed |= ImGui::Checkbox(tr_lit("Espejo vertical"), &e.place.flip_v);
    ImGui::EndDisabled();
    ImGui::PopID();
    if (!whole) {
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextDisabled("%s", tr_lit("La malla de este objeto no se puede reescribir (es un .x o su autor la cifró): sólo se puede mover."));
        ImGui::PopTextWrapPos();
    }
    ImGui::PopItemWidth();
}

void draw_texture_tab(State& s, const ScoTextureWindowIn& in) {
    // the chosen object is read when nothing is under way for another
    {
        ObjectPtr o;
        {
            std::lock_guard<std::mutex> lk(s.mu);
            o.swap(s.read);
        }
        if (o) s.asked.clear(), take_object(s, o);
    }
    const bool edited = std::any_of(s.edits.begin(), s.edits.end(), [](const auto& e) { return e.second.edit.any(); });
    const fs::path want = in.chosen.empty() ? fs::path{} : in.chosen[0].first;
    if (!want.empty() && (!s.object || s.object->sco != want)) {
        bool go = !edited;
        if (edited) {
            ImGui::TextColored(ImVec4(1.f, 0.82f, 0.35f, 1.f), "%s", tr_lit("Elegiste otro objeto y acá hay cambios sin guardar."));
            ImGui::SameLine();
            go = ImGui::Button(tr_lit("Pasar al otro"));
        }
        if (go && !s.reader.busy() && s.asked != want) {
            s.asked = want;
            s.reader.go([&s, want, root = in.omsi_root] {
                auto o = std::make_shared<st::Object>(st::read_object(want, root));
                std::lock_guard<std::mutex> lk(s.mu);
                s.read = std::move(o);
            });
        }
    }
    if (!s.object) {
        ImGui::TextUnformatted(s.reader.busy() ? tr_lit("leyendo...") : tr_lit("Elegí un objeto (.sco)"));
        return;
    }
    ImGui::TextUnformatted(path_utf8(s.object->sco.filename()).c_str());
    if (!s.object->why.empty() || s.textures.empty()) {
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted(s.object->why.empty() ? tr_lit("Este objeto no tiene texturas para usar.") : tr_lit(s.object->why.c_str()));
        ImGui::PopTextWrapPos();
        return;
    }
    // its textures, in a row
    for (std::size_t i = 0; i < s.textures.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (i) {
            ImGui::SameLine();
            if (ImGui::GetContentRegionAvail().x < 58.f) ImGui::NewLine();
        }
        const auto pv = texture_preview(s.textures[i]);
        const bool on = static_cast<int>(i) == s.current;
        const auto it = s.edits.find(s.textures[i]);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##tex", ImVec2(50.f, 50.f)) && !on) s.current = static_cast<int>(i), s.layer = -1, s.picking = false, ++s.rev;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_utf8(s.textures[i].filename()).c_str());
        auto* dl = ImGui::GetWindowDrawList();
        if (pv.id) dl->AddImage(static_cast<ImTextureID>(pv.id), p, ImVec2(p.x + 50.f, p.y + 50.f));
        else dl->AddRectFilled(p, ImVec2(p.x + 50.f, p.y + 50.f), IM_COL32(60, 64, 72, 255));
        if (on) dl->AddRect(p, ImVec2(p.x + 50.f, p.y + 50.f), IM_COL32(80, 200, 255, 255), 0.f, 0, 2.5f);
        if (it != s.edits.end() && it->second.edit.any()) dl->AddCircleFilled(ImVec2(p.x + 43.f, p.y + 7.f), 4.5f, IM_COL32(255, 170, 40, 255));
        ImGui::PopID();
    }
    const fs::path tex = s.textures[static_cast<std::size_t>(s.current)];
    One& one = s.edits[tex];
    bool changed = false;
    const float foot = ImGui::GetFrameHeightWithSpacing() * 2.f + 8.f;
    const float left = (std::max)(240.f, ImGui::GetContentRegionAvail().x * 0.5f);
    if (ImGui::BeginChild("##izq", ImVec2(left, -foot))) draw_views(s, tex, one, changed);
    ImGui::EndChild();
    ImGui::SameLine();
    if (ImGui::BeginChild("##der", ImVec2(0.f, -foot))) draw_controls(s, in, tex, one, changed);
    ImGui::EndChild();
    if (changed) one.rev = ++s.rev; // (a number never used: the painter keeps what it made by it)
    const float vw = (std::clamp)(left - 16.f, 160.f, 640.f);
    paint(s, static_cast<int>(vw), static_cast<int>(vw * 0.72f));

    const bool any = std::any_of(s.edits.begin(), s.edits.end(), [](const auto& e) { return e.second.edit.any(); });
    ImGui::SetNextItemWidth(190.f);
    ImGui::InputText(tr_lit("Nombre de la copia"), s.name, sizeof(s.name));
    ImGui::SameLine();
    ImGui::Checkbox(tr_lit("En todos los iguales del mapa"), &s.every);
    const auto save = [&](bool put) {
        std::vector<std::pair<fs::path, st::Edit>> edits;
        for (const auto& [t, e] : s.edits) edits.emplace_back(t, e.edit);
        s.saver.go([&s, put, o = s.object, edits = std::move(edits), root = in.omsi_root, name = std::string(s.name)] {
            auto r = st::save_edited(*o, edits, root / "Sceneryobjects" / kEditedFolder, name, root, s.full);
            std::lock_guard<std::mutex> lk(s.mu);
            s.saved = std::move(r), s.saved_from = put ? o->sco : fs::path{};
        });
    };
    ImGui::BeginDisabled(!any || s.saver.busy());
    if (ImGui::Button(s.saver.busy() ? tr_lit("Calculando...") : tr_lit("Guardar una copia y ponerla en el mapa"))) save(true);
    tip_folder(kEditedFolder);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Sólo guardar"))) save(false);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Descartar cambios"))) {
        for (auto& [t, e] : s.edits) e = One{{}, ++s.rev};
        s.layer = -1;
    }
    ImGui::EndDisabled();
}

// ---- "Hornear" ----

void draw_bake_tab(State& s, const ScoTextureWindowIn& in) {
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(tr_lit("Junta las texturas de los objetos elegidos en una sola: menos texturas y menos trabajo para el juego. Los originales no se tocan."));
    if (in.chosen.empty()) ImGui::TextUnformatted(tr_lit("Elegí uno o más objetos en el mapa (Ctrl+clic para sumar)."));
    ImGui::PopTextWrapPos();
    std::vector<fs::path> now;
    for (const auto& [f, n] : in.chosen) now.push_back(f);
    if (!now.empty() && ImGui::BeginChild("##elegidos", ImVec2(0.f, (std::min)(5.f, static_cast<float>(now.size()) + 0.4f) * ImGui::GetTextLineHeightWithSpacing() + 8.f), ImGuiChildFlags_Borders))
        for (const auto& [f, n] : in.chosen) ImGui::Text("%s  x%d", path_utf8(f.filename()).c_str(), n);
    if (!now.empty()) ImGui::EndChild();
    if (s.result && !s.written && s.result_of != now) s.result.reset(), s.out_of_it.clear(); // (it was about others)

    ImGui::SetNextItemWidth(200.f);
    ImGui::InputText(tr_lit("Nombre"), s.bake_name, sizeof(s.bake_name));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110.f);
    const char* sizes[] = {"1024", "2048", "4096"};
    bool again = ImGui::Combo(tr_lit("Tamaño máximo"), &s.largest, sizes, 3);
    again |= ImGui::Checkbox(tr_lit("Cortar las caras que repiten la textura"), &s.cut);
    ImGui::Checkbox(tr_lit("Al terminar, cambiarlos en el mapa"), &s.put);
    ImGui::SameLine();
    ImGui::BeginDisabled(!s.put);
    ImGui::Checkbox(tr_lit("En todos los iguales del mapa"), &s.bake_every);
    ImGui::EndDisabled();

    const bool busy = s.saver.busy();
    const auto go = [&](bool write) {
        st::BakeIn b;
        b.objects = now, b.omsi_root = in.omsi_root, b.folder = in.omsi_root / "Sceneryobjects" / kBakedFolder, b.name = s.bake_name;
        b.largest = 1024 << s.largest, b.cut = s.cut, b.write = write, b.keep_out = s.out_of_it;
        s.progress.done = 0.f, s.progress.stop = false;
        s.result_of = now, s.written = write;
        if (write) s.result.reset();
        s.saver.go([&s, b = std::move(b)] {
            auto r = st::bake(b, s.full, &s.progress);
            std::lock_guard<std::mutex> lk(s.mu);
            s.baked = std::move(r);
        });
    };
    if (busy) {
        ImGui::ProgressBar(s.progress.done, ImVec2(-90.f, 0.f), s.written ? tr_lit("Horneando en segundo plano…") : tr_lit("Calculando..."));
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cancelar"), ImVec2(-1.f, 0.f))) s.progress.stop = true;
    } else {
        ImGui::BeginDisabled(now.empty());
        if (ImGui::Button(tr_lit("Ver qué entra"))) go(false);
        else if (again && s.result && !s.written) go(false);
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Hornear"))) go(true);
        tip_folder(kBakedFolder);
        ImGui::EndDisabled();
    }
    if (!s.result) return;
    const auto& r = *s.result;
    ImGui::SeparatorText(s.written && r.error.empty() ? tr_lit("Listo") : tr_lit("Qué sale"));
    if (!r.error.empty()) ImGui::TextColored(ImVec4(1.f, 0.6f, 0.4f, 1.f), "%s", tr_lit(r.error.c_str()));
    if (ImGui::BeginChild("##sale")) {
        if (r.error.empty()) {
            ImGui::Text(tr_lit("Una textura de %d x %d con %d adentro, al %.0f %% de su tamaño."), r.w, r.h, r.textures, static_cast<double>(r.scale) * 100.0);
            ImGui::Text(tr_lit("Materiales para dibujar: %d en vez de %d. Triángulos: %d en vez de %d."), r.materials_after, r.materials_before, static_cast<int>(r.triangles_after), static_cast<int>(r.triangles_before));
            if (r.scale < 0.5f) ImGui::TextColored(ImVec4(1.f, 0.82f, 0.35f, 1.f), "%s", tr_lit("Se van a ver borrosas: elegí menos objetos, una textura más grande o dejá afuera alguna."));
        }
        if (!r.refused.empty() && ImGui::TreeNodeEx(tr_lit("Objetos que quedan como están"), ImGuiTreeNodeFlags_DefaultOpen)) {
            for (const auto& [o, w] : r.refused) ImGui::BulletText("%s: %s", o.c_str(), tr_lit(w.c_str()));
            ImGui::TreePop();
        }
        if (!r.left.empty() && ImGui::TreeNodeEx(tr_lit("Partes que conservan su textura"), ImGuiTreeNodeFlags_DefaultOpen)) {
            for (const auto& l : r.left) ImGui::BulletText("%s, %s: %s", l.object.c_str(), l.texture.c_str(), tr_lit(st::why_text(l.why)));
            ImGui::TreePop();
        }
        if (!s.written && (!r.inside.empty() || !s.out_of_it.empty()) && ImGui::TreeNodeEx(tr_lit("Texturas que entran (destildá para dejarla afuera)"))) {
            std::vector<fs::path> all = r.inside;
            all.insert(all.end(), s.out_of_it.begin(), s.out_of_it.end());
            ImGui::BeginDisabled(busy);
            for (std::size_t i = 0; i < all.size(); ++i) {
                bool on = i < r.inside.size();
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Checkbox(path_utf8(all[i].filename()).c_str(), &on)) {
                    if (on) std::erase(s.out_of_it, all[i]);
                    else s.out_of_it.push_back(all[i]);
                    go(false);
                }
                ImGui::PopID();
                if (s.saver.busy()) break;
            }
            ImGui::EndDisabled();
            ImGui::TreePop();
        }
    }
    ImGui::EndChild();
}

std::unique_ptr<State> g_state;

} // namespace

void stop_sco_texture_window() { g_state.reset(); }

bool draw_sco_texture_window(const ScoTextureWindowIn& in) {
    auto& s = g_state;
    const bool open = in.open && *in.open;
    if (!open && !s) return false;
    if (!s) s = std::make_unique<State>();

    // what the workers finished
    std::optional<st::Saved> saved;
    std::optional<st::BakeOut> baked;
    fs::path from;
    {
        std::lock_guard<std::mutex> lk(s->mu);
        saved.swap(s->saved), baked.swap(s->baked);
        from = s->saved_from;
    }
    const auto say = [&](const std::string& m) {
        if (in.status) in.status(m);
    };
    if (saved) {
        if (!saved->error.empty()) say(tr_lit(saved->error.c_str()));
        else {
            const int n = !from.empty() && in.swap ? in.swap({{from, saved->sco}}, s->every) : 0;
            say(tr_lit("Copia guardada: ") + path_utf8(saved->sco.lexically_relative(in.omsi_root)) + (n ? tr_lit(" | cambiados en el mapa: ") + std::to_string(n) : std::string{}));
            s->edits.clear(), ++s->rev, s->layer = -1; // (nothing left to save: the copy is the one chosen now)
        }
    }
    if (baked) {
        s->result = std::move(baked);
        if (s->written) {
            if (!s->result->error.empty()) {
                s->written = false;
                say(tr_lit(s->result->error.c_str()));
            } else {
                const int n = s->put && in.swap ? in.swap(s->result->made, s->bake_every) : 0;
                say(tr_lit("Copia guardada: ") + path_utf8(s->result->texture.lexically_relative(in.omsi_root)) + (n ? tr_lit(" | cambiados en el mapa: ") + std::to_string(n) : std::string{}));
            }
        }
    }
    if (!open) { // closed: what it had read goes, once nobody uses it
        if (!s->reader.busy() && !s->painter.busy() && !s->saver.busy() && std::none_of(s->edits.begin(), s->edits.end(), [](const auto& e) { return e.second.edit.any(); })) s.reset();
        return s != nullptr;
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2((std::min)(860.f, vp->WorkSize.x * 0.9f), (std::min)(720.f, vp->WorkSize.y * 0.9f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + 392.f, vp->Pos.y + 88.f), ImGuiCond_FirstUseEver); // (beside the side panel)
    if (ImGui::Begin((std::string(tr_lit("Texturas del objeto")) + "###sco_texture_win").c_str(), in.open, ImGuiWindowFlags_NoCollapse)) {
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) *in.open = false;
        const int ask = in.tab ? std::exchange(*in.tab, -1) : -1;
        if (ImGui::BeginTabBar("##pestanas")) {
            if (ImGui::BeginTabItem(tr_lit("Textura"), nullptr, ask == 0 ? ImGuiTabItemFlags_SetSelected : 0)) {
                draw_texture_tab(*s, in);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(tr_lit("Hornear en una sola textura"), nullptr, ask == 1 ? ImGuiTabItemFlags_SetSelected : 0)) {
                draw_bake_tab(*s, in);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    return true;
}

} // namespace omsi::ui
