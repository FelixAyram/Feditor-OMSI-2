#include "ui/pbr_window.hpp"

#include "imgui.h"
#include "omsi/path_utf8.hpp"
#include "omsi/pbr_maps.hpp"
#include "ui/i18n.hpp"

#include <windows.h>
#include <shobjidl.h>

#include <algorithm>
#include <optional>

namespace omsi::ui {

using i18n::tr_lit;
namespace fs = std::filesystem;
namespace mt = omsi::material;

namespace {

std::optional<fs::path> ask_folder(HWND owner) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::optional<fs::path> out;
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
        DWORD o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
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

struct State {
    mt::PbrJob job;
    std::string key;
    std::vector<mt::Item> items;
    std::array<bool, mt::kMapCount> maps{true, true, false, false, false, false, false, true};
    int view = 0;
    bool asked = false, replace = false;
};

} // namespace

void draw_pbr_window(const PbrWindowIn& in) {
    static State s;
    const char* names[mt::kMapCount] = {tr_lit("Normales"),  tr_lit("Altura / bump (parallax)"), tr_lit("Desplazamiento (16 bits)"),
                                        tr_lit("Oclusión ambiental (AO)"), tr_lit("Rugosidad"), tr_lit("Metal"),
                                        tr_lit("Color base (sin sombras)"), tr_lit("ORM (AO + rugosidad + metal)")};
    if (in.open && *in.open) {
        if (in.key != s.key && !in.key.empty() && !s.job.running() && !s.job.pending()) {
            s.key = in.key;
            s.items.clear();
            for (const auto& t : in.textures) {
                mt::Item i;
                i.texture = t;
                i.prm = mt::guess(t);
                s.items.push_back(std::move(i));
            }
        }
        ImGui::SetNextWindowSize(ImVec2(470.f, 620.f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetMainViewport()->Pos.x + 392.f, ImGui::GetMainViewport()->Pos.y + 88.f), ImGuiCond_FirstUseEver); // (beside the side panel)
        if (ImGui::Begin((std::string(tr_lit("Materiales (normal, relieve, PBR)")) + "###relief_win").c_str(), in.open,
                         ImGuiWindowFlags_NoCollapse)) {
            if (in.open && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::IsAnyItemActive() &&
                ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                *in.open = false;
            if (s.items.empty()) {
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextUnformatted(in.key.empty() ? tr_lit("Elegí un .sco o un .sli en el mapa.")
                                                      : tr_lit("Este elemento no tiene texturas para usar."));
                ImGui::PopTextWrapPos();
            } else {
                ImGui::TextUnformatted(in.name.c_str());
                ImGui::SeparatorText(tr_lit("Mapas a generar"));
                for (int m = 0; m < mt::kMapCount; ++m) {
                    ImGui::PushID(m);
                    ImGui::Checkbox(names[m], &s.maps[static_cast<std::size_t>(m)]);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("<%s>%s.png\n%s", tr_lit("textura"), mt::map_suffix(m),
                                          m == mt::kHeight || m == mt::kDisplacement || m == mt::kAlbedo
                                              ? tr_lit("Para Blender y otros programas; openOMSI no lo lee.")
                                              : tr_lit("openOMSI lo usa solo con estar al lado de la textura (gráficos Enhanced)."));
                    if (m % 2 == 0) ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.52f);
                    ImGui::PopID();
                }
                const bool run = s.job.running();
                const bool any = std::any_of(s.maps.begin(), s.maps.end(), [](bool b) { return b; });
                ImGui::Spacing();
                if (run) {
                    ImGui::ProgressBar(s.job.progress(), ImVec2(-90.f, 0.f), tr_lit("Generando en segundo plano..."));
                    ImGui::SameLine();
                    if (ImGui::Button(tr_lit("Cancelar"), ImVec2(-1.f, 0.f))) s.job.cancel();
                } else {
                    ImGui::BeginDisabled(!any);
                    if (ImGui::Button(tr_lit("Generar mapas"), ImVec2(-1.f, 30.f))) {
                        s.asked = false;
                        s.job.start(s.items, s.maps, in.temp_dir);
                    }
                    ImGui::EndDisabled();
                    if (s.job.pending() && ImGui::Button(tr_lit("Guardar las texturas nuevas..."), ImVec2(-1.f, 0.f))) s.asked = false;
                }
                const auto res = s.job.items();
                const bool have = !run && s.job.pending();
                if (have) {
                    ImGui::SetNextItemWidth(-1.f);
                    if (ImGui::BeginCombo("##ver", (std::string(tr_lit("Ver: ")) + names[s.view]).c_str())) {
                        for (int m = 0; m < mt::kMapCount; ++m)
                            if (s.maps[static_cast<std::size_t>(m)] && ImGui::Selectable(names[m], s.view == m)) s.view = m;
                        ImGui::EndCombo();
                    }
                }
                ImGui::Separator();
                if (ImGui::BeginChild("##mat_rows")) {
                    for (std::size_t i = 0; i < s.items.size(); ++i) {
                        auto& it = s.items[i];
                        ImGui::PushID(static_cast<int>(i));
                        const auto pic = [&](const fs::path& p) {
                            const auto id = in.thumb && !p.empty() ? in.thumb(p) : 0;
                            if (id) ImGui::Image(static_cast<ImTextureID>(id), ImVec2(72.f, 72.f));
                            else ImGui::Dummy(ImVec2(72.f, 72.f));
                        };
                        pic(it.texture);
                        if (have && i < res.size() && res[i].texture == it.texture) {
                            ImGui::SameLine();
                            pic(res[i].temp[static_cast<std::size_t>(s.view)]);
                        }
                        ImGui::SameLine();
                        ImGui::BeginGroup();
                        ImGui::Checkbox(path_utf8(it.texture.filename()).c_str(), &it.on);
                        const float w = (std::max)(80.f, ImGui::GetContentRegionAvail().x - 86.f);
                        ImGui::SetNextItemWidth(w);
                        int lv = in.relief ? in.relief(it.texture) : 0;
                        if (ImGui::SliderInt(tr_lit("Relieve"), &lv, 0, 7, lv == 0 ? tr_lit("sin relieve") : "%d") && in.set_relief) {
                            in.set_relief(it.texture, lv);
                            it.prm.relief = static_cast<float>(lv);
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Se ve ya en el mapa. De 5 a 7 suma profundidad (parallax) de cerca."));
                        if (ImGui::IsItemDeactivatedAfterEdit() && in.relief_commit) in.relief_commit();
                        ImGui::SetNextItemWidth(w);
                        ImGui::SliderFloat(tr_lit("Rugosidad"), &it.prm.roughness, 0.f, 1.f, "%.2f");
                        ImGui::SetNextItemWidth(w);
                        ImGui::SliderFloat(tr_lit("Metal"), &it.prm.metal, 0.f, 1.f, "%.2f");
                        ImGui::SetNextItemWidth(w);
                        ImGui::SliderFloat("AO", &it.prm.occlusion, 0.f, 1.f, "%.2f");
                        ImGui::Checkbox(tr_lit("Invertir (lo oscuro sale)"), &it.prm.invert);
                        if (!run && i < res.size() && res[i].done && res[i].failed)
                            ImGui::TextColored(ImVec4(1.f, 0.5f, 0.4f, 1.f), "%s", tr_lit("No se pudo leer esta textura"));
                        ImGui::EndGroup();
                        ImGui::Separator();
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
            }
        }
        ImGui::End();
    }
    // finished: ask before anything is written beside the game's files
    const char* title = tr_lit("Guardar texturas nuevas");
    const std::string pid = std::string(title) + "###pbr_save";
    if (s.job.pending() && !s.asked) {
        s.asked = true;
        s.replace = false;
        ImGui::OpenPopup(pid.c_str());
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(pid.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text(tr_lit("Se generaron %d texturas nuevas. ¿Dónde las guardo?"), s.job.file_count());
        ImGui::TextDisabled("%s", tr_lit("Las originales no se tocan. OMSI 2 ignora las nuevas; openOMSI las usa solo."));
        const int old = s.job.existing({});
        if (old > 0) {
            char b[200];
            std::snprintf(b, sizeof(b), tr_lit("Reemplazar %d que ya existen"), old);
            ImGui::Checkbox(b, &s.replace);
        }
        auto finish = [&](const fs::path& dir) {
            int bad = 0;
            const int n = s.job.save(dir, s.replace, bad);
            std::string m = std::string(tr_lit("Texturas guardadas: ")) + std::to_string(n);
            if (bad) m += std::string(" | ") + tr_lit("no se pudieron escribir: ") + std::to_string(bad);
            if (in.status) in.status(m);
            ImGui::CloseCurrentPopup();
        };
        ImGui::Spacing();
        if (ImGui::Button(tr_lit("Al lado de cada textura"), ImVec2(190.f, 0.f))) finish({});
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("En otra carpeta..."), ImVec2(150.f, 0.f)))
            if (const auto d = ask_folder(static_cast<HWND>(in.owner))) finish(*d);
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Ver antes"), ImVec2(100.f, 0.f))) {
            if (in.open) *in.open = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Descartar"), ImVec2(100.f, 0.f))) {
            s.job.discard();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

} // namespace omsi::ui
