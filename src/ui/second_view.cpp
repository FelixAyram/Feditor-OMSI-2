#include "ui/second_view.hpp"

#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "input/luna_camera.hpp"
#include "ui/i18n.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/second_window.hpp"
#include "ui/theme.hpp"

#include <d3d12.h>
#include <imgui.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace omsi::ui::second {
namespace {

using Microsoft::WRL::ComPtr;
constexpr float kPi = 3.14159265f;

// The view's picture for ImGui. The renderer makes the texture again when the size or the quality changes: another of
// the four places is written then, and the old texture lives until no frame shows it.
struct Picture {
    D3D12_CPU_DESCRIPTOR_HANDLE cpu[4]{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu[4]{};
    bool made = false;
    int at = 0;
    ComPtr<ID3D12Resource> tex;
    std::vector<std::pair<int, ComPtr<ID3D12Resource>>> old;
};
Picture g_pic;

ImTextureID picture(gfx::dx12::HelloO3dRenderer& r, ImGuiOverlay& overlay) {
    auto& p = g_pic;
    const int fr = ImGui::GetFrameCount();
    std::erase_if(p.old, [&](const auto& o) { return fr - o.first > 12; });
    if (!p.made) {
        for (int k = 0; k < 4; ++k)
            if (!overlay.alloc_srv(&p.cpu[k], &p.gpu[k])) return 0;
        p.made = true;
    }
    if (ID3D12Resource* t = r.second_view_texture(); t && t != p.tex.Get()) {
        if (p.tex) p.old.push_back({fr, p.tex});
        p.tex = t;
        p.at = (p.at + 1) % 4;
        D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0, 1, 2, D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1); // (what the scene leaves in alpha is not see-through)
        sv.Texture2D.MipLevels = 1;
        r.dx12_device()->CreateShaderResourceView(t, &sv, p.cpu[p.at]);
    }
    return p.tex ? static_cast<ImTextureID>(p.gpu[p.at].ptr) : 0;
}

struct State {
    input::LunaCamera cam;
    bool seeded = false, follow = true, shown = false;
};
State g;

void from_above() {
    g.cam.theta = -0.5f * kPi; // north up
    g.cam.phi = 0.02f;
    g.cam.orthographic = true;
}
void side(const float theta) {
    g.cam.theta = theta;
    g.cam.phi = 0.5f * kPi;
    g.cam.orthographic = true;
}
void free_look() {
    g.cam.phi = 0.32f * kPi;
    g.cam.orthographic = false;
}

void buttons(const input::LunaCamera& main) {
    const auto one = [](const char* name, const bool lit, const char* tip) {
        if (lit) {
            ImGui::PushStyleColor(ImGuiCol_Button, theme::rgb(theme::accent));
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::crust));
        }
        const bool hit = ImGui::SmallButton(name);
        if (lit) ImGui::PopStyleColor(2);
        if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
        ImGui::SameLine();
        return hit;
    };
    const auto near_to = [](float a, float b) { return std::fabs(std::remainder(a - b, 2.f * kPi)) < 0.01f; };
    const bool flat = near_to(g.cam.phi, 0.5f * kPi);
    if (one(i18n::tr_lit("Superior"), g.cam.phi < 0.05f, i18n::tr_lit("Desde arriba, con el norte arriba (como el numpad 7)"))) from_above();
    if (one(i18n::tr_lit("Frente"), flat && near_to(g.cam.theta, -0.5f * kPi), nullptr)) side(-0.5f * kPi);
    if (one(i18n::tr_lit("Derecha"), flat && near_to(g.cam.theta, 0.f), nullptr)) side(0.f);
    if (one(i18n::tr_lit("Libre"), !g.cam.orthographic, i18n::tr_lit("Vista normal, en perspectiva"))) free_look();
    if (one(i18n::tr_lit("Orto"), g.cam.orthographic, i18n::tr_lit("Ortográfica: sin perspectiva (como el numpad 5)"))) g.cam.toggle_orthographic();
    ImGui::Checkbox(i18n::tr_lit("Seguir la cámara"), &g.follow);
    ImGui::SameLine();
    if (ImGui::SmallButton(i18n::tr_lit("Igual a la principal"))) {
        g.cam.theta = main.theta, g.cam.phi = main.phi, g.cam.radius = main.radius, g.cam.orthographic = main.orthographic;
        g.cam.target_x = main.target_x, g.cam.target_y = main.target_y, g.cam.target_z = main.target_z;
    }
}

// true while it is being moved
bool mouse(const ImVec2 size, const input::LunaCamera& main) {
    const ImGuiIO& io = ImGui::GetIO();
    auto& c = g.cam;
    bool moved = false;
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.f) {
        c.radius = (std::clamp)(c.radius * std::pow(0.88f, io.MouseWheel), 3.f, (std::max)(main.max_radius, 2000.f));
        moved = true;
    }
    if (!ImGui::IsItemActive()) return moved;
    const float dx = io.MouseDelta.x, dy = io.MouseDelta.y;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || (ImGui::IsMouseDown(ImGuiMouseButton_Left) && io.KeyShift)) {
        const float way = c.mirror_x ? 1.f : -1.f;
        c.theta -= way * dx * 0.006f;
        c.phi = (std::clamp)(c.phi - dy * 0.006f, 0.02f, kPi - 0.05f);
        return true;
    }
    if (dx == 0.f && dy == 0.f) return true;
    // the ground under the mouse goes with it
    g.follow = false;
    const float m_px = (c.orthographic ? 2.f * (std::max)(c.radius * 0.45f, 5.f) : 2.f * std::tan(c.fov_y_rad * 0.5f) * c.radius) / (std::max)(size.y, 1.f);
    const float fx = -std::cos(c.theta), fy = -std::sin(c.theta), hand = c.mirror_x ? 1.f : -1.f;
    c.target_x -= fy * hand * dx * m_px;
    c.target_y += fx * hand * dx * m_px;
    if (c.orthographic) {
        const float up = std::cos(c.phi), z = std::sin(c.phi);
        c.target_x += fx * up * dy * m_px, c.target_y += fy * up * dy * m_px, c.target_z += z * dy * m_px;
    } else {
        const float k = 1.f / (std::max)(0.3f, std::fabs(std::cos(c.phi)));
        c.target_x += fx * dy * m_px * k, c.target_y += fy * dy * m_px * k;
        if (main.sample_ground_xy)
            if (const auto h = main.sample_ground_xy(c.target_x, c.target_y)) c.target_z = *h;
    }
    return true;
}

} // namespace

void forget_view(gfx::dx12::HelloO3dRenderer* renderer) {
    if (renderer && (g_pic.tex || !g_pic.old.empty())) {
        try {
            renderer->wait_gpu_idle_for_upload("second view forgotten");
        } catch (...) { // (the device is gone: there is nothing to wait for)
        }
    }
    g_pic = {};
    g.seeded = g.shown = false;
    g.follow = true;
}

void draw_view(gfx::dx12::HelloO3dRenderer& renderer, ImGuiOverlay& overlay, const input::LunaCamera& main) {
    const bool there = view();
    bool& floating = view_window();
    const auto off = [&] {
        if (!g.shown) return;
        g.shown = false;
        renderer.set_second_view(nullptr, 0, 0, false); // (waits for the frames that show it)
        g_pic.tex.Reset();
        g_pic.old.clear();
    };
    if (!possible() || (!there && !floating)) return off();
    auto& c = g.cam;
    if (!g.seeded) {
        g.seeded = true;
        c.radius = (std::max)(main.radius, 20.f);
        c.theta = main.theta;
        c.target_x = main.target_x, c.target_y = main.target_y, c.target_z = main.target_z;
        if (main.orthographic) free_look(); // what the other one is not
        else from_above();
    }
    c.mirror_x = main.mirror_x;
    c.z_up = main.z_up;
    if (g.follow) c.target_x = main.target_x, c.target_y = main.target_y, c.target_z = main.target_z;

    const Area area(there);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (there) {
        const Rect r = view_area();
        ImGui::SetNextWindowPos(r.pos);
        ImGui::SetNextWindowSize(r.size);
        flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    } else {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(640.f, 420.f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(320.f, 220.f), ImVec2(8192.f, 8192.f));
    }
    const std::string title = std::string(i18n::tr_lit("Segunda vista 3D")) + (there ? "###second_view_there" : "###second_view");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f, 6.f));
    const bool open = ImGui::Begin(title.c_str(), there ? nullptr : &floating, flags);
    ImGui::PopStyleVar(there ? 2 : 1);
    if (open) {
        buttons(main);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImVec2 size = ImGui::GetContentRegionAvail();
        size = ImVec2((std::max)(size.x, 64.f), (std::max)(size.y, 64.f));
        ImGui::InvisibleButton("##picture", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        const bool held = mouse(size, main);

        gfx::dx12::HelloO3dRenderer::MirrorView v{};
        c.build_world_view_proj(size.x / size.y, v.view_proj_transposed);
        c.eye_position(v.eye[0], v.eye[1], v.eye[2]);
        v.range = 6000.f; // (what is loaded round the editor's camera is less than this)
        // a square picture stretched to the window: as fine as its longer side, in steps (each one is made anew)
        int px = 512;
        for (const int s : {768, 1024, 1536, 2048})
            if (static_cast<float>(px) < (std::max)(size.x, size.y) * 0.85f) px = s;
        renderer.set_second_view(&v, px, held ? 1 : 2, !c.orthographic);
        g.shown = true;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 to(at.x + size.x, at.y + size.y);
        if (const ImTextureID id = picture(renderer, overlay)) dl->AddImage(id, at, to);
        else dl->AddRectFilled(at, to, ImGui::GetColorU32(theme::rgb(theme::crust)));
        if (ImGui::IsItemHovered()) {
            dl->AddText(ImVec2(at.x + 9.f, to.y - ImGui::GetTextLineHeight() - 7.f), IM_COL32(0, 0, 0, 200), i18n::tr_lit("Arrastrar: mover   Rueda: acercar   Botón del medio o Shift: girar"));
            dl->AddText(ImVec2(at.x + 8.f, to.y - ImGui::GetTextLineHeight() - 8.f), IM_COL32(255, 255, 255, 220), i18n::tr_lit("Arrastrar: mover   Rueda: acercar   Botón del medio o Shift: girar"));
        }
    } else {
        off(); // (rolled out of sight: not drawn either)
    }
    ImGui::End();
}

} // namespace omsi::ui::second
