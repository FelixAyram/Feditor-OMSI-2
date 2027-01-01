#include "ui/second_window.hpp"
#include "ui/second_view.hpp"

#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "omsi/logger.hpp"
#include "ui/i18n.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/monitors.hpp"
#include "ui/theme.hpp"
#include "ui/win32_dark.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <imgui_impl_dx12.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <vector>

namespace omsi::ui::second {
namespace {

using Microsoft::WRL::ComPtr;
constexpr UINT kBuffers = 3;

struct Window {
    HWND hwnd = nullptr;
    monitors::Monitor at;
    ComPtr<IDXGISwapChain3> chain;
    ComPtr<ID3D12DescriptorHeap> rtvs, dsv;
    ComPtr<ID3D12Resource> buffers[kBuffers], depth;
    std::vector<ComPtr<ID3D12CommandAllocator>> allocators; // one per frame of the renderer: it waits for the slot
    ComPtr<ID3D12GraphicsCommandList> list;
};
Window g_w;
GLFWwindow* g_main = nullptr;
gfx::dx12::HelloO3dRenderer* g_renderer = nullptr;
ID3D12DescriptorHeap* g_textures = nullptr;
unsigned g_down = 0; // mouse buttons pressed on it
bool g_failed = false; // it could not be made: not tried again until something is chosen
bool g_view_window = false;
int g_look = 0; // frames until the monitors are looked at again

HWND main_hwnd() { return g_main ? glfwGetWin32Window(g_main) : nullptr; }

void mouse_at(const LPARAM lp) {
    if (ImGui::GetCurrentContext())
        ImGui::GetIO().AddMousePosEvent(kX + static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
}
void button(const HWND h, const int b, const bool down) {
    if (!ImGui::GetCurrentContext()) return;
    if (down) {
        if (!g_down) SetCapture(h);
        g_down |= 1u << b;
        // the keyboard stays with the editor's window, whatever program had it
        if (GetForegroundWindow() != main_hwnd()) SetForegroundWindow(main_hwnd());
    } else {
        if (!(g_down & (1u << b))) return;
        g_down &= ~(1u << b);
        if (!g_down) ReleaseCapture();
    }
    ImGui::GetIO().AddMouseButtonEvent(b, down);
}
LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDOWN: mouse_at(lp); button(h, 0, true); return 0;
    case WM_LBUTTONUP: mouse_at(lp); button(h, 0, false); return 0;
    case WM_RBUTTONDOWN: mouse_at(lp); button(h, 1, true); return 0;
    case WM_RBUTTONUP: mouse_at(lp); button(h, 1, false); return 0;
    case WM_MBUTTONDOWN: mouse_at(lp); button(h, 2, true); return 0;
    case WM_MBUTTONUP: mouse_at(lp); button(h, 2, false); return 0;
    case WM_CAPTURECHANGED: // (taken away in the middle of a drag: nothing stays pressed)
        for (int b = 0; b < 3; ++b)
            if ((g_down & (1u << b)) && ImGui::GetCurrentContext()) ImGui::GetIO().AddMouseButtonEvent(b, false);
        g_down = 0;
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        if (ImGui::GetCurrentContext()) {
            const float d = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / static_cast<float>(WHEEL_DELTA);
            if (msg == WM_MOUSEWHEEL) ImGui::GetIO().AddMouseWheelEvent(0.f, d);
            else ImGui::GetIO().AddMouseWheelEvent(-d, 0.f);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && ImGui::GetCurrentContext()) {
            LPWSTR c = reinterpret_cast<LPWSTR>(IDC_ARROW);
            switch (ImGui::GetMouseCursor()) {
            case ImGuiMouseCursor_TextInput: c = reinterpret_cast<LPWSTR>(IDC_IBEAM); break;
            case ImGuiMouseCursor_ResizeAll: c = reinterpret_cast<LPWSTR>(IDC_SIZEALL); break;
            case ImGuiMouseCursor_ResizeEW: c = reinterpret_cast<LPWSTR>(IDC_SIZEWE); break;
            case ImGuiMouseCursor_ResizeNS: c = reinterpret_cast<LPWSTR>(IDC_SIZENS); break;
            case ImGuiMouseCursor_ResizeNESW: c = reinterpret_cast<LPWSTR>(IDC_SIZENESW); break;
            case ImGuiMouseCursor_ResizeNWSE: c = reinterpret_cast<LPWSTR>(IDC_SIZENWSE); break;
            case ImGuiMouseCursor_Hand: c = reinterpret_cast<LPWSTR>(IDC_HAND); break;
            case ImGuiMouseCursor_NotAllowed: c = reinterpret_cast<LPWSTR>(IDC_NO); break;
            default: break;
            }
            SetCursor(LoadCursorW(nullptr, c));
            return TRUE;
        }
        break;
    case WM_CLOSE:
        monitors::prefs().second_on = false;
        monitors::save();
        return 0;
    default: break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void close() {
    if (!g_w.hwnd) return;
    // what the mouse held there is let go
    if (g_down && GetCapture() == g_w.hwnd) ReleaseCapture();
    g_down = 0;
    if (g_renderer) {
        try {
            g_renderer->wait_gpu_idle_for_upload("second window");
        } catch (...) { // (the device is gone: there is nothing to wait for)
        }
    }
    const HWND h = g_w.hwnd;
    g_w = {};
    DestroyWindow(h);
    log::info("second window closed");
}

bool open(const monitors::Monitor& m) {
    static const wchar_t* const kClass = L"FeditorSecond";
    static const bool s_class = [] {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        wc.hbrBackground = dark::bg_brush();
        return RegisterClassExW(&wc) != 0;
    }();
    if (!s_class) return false;
    // owned by the editor's: minimized with it, in front with it, and without a button of its own in the taskbar
    g_w.hwnd = CreateWindowExW(WS_EX_NOACTIVATE, kClass, L"Feditor", WS_POPUP, m.x, m.y, m.w, m.h, main_hwnd(), nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!g_w.hwnd) return false;
    g_w.at = m;
    ID3D12Device* dev = g_renderer->dx12_device();
    const auto make = [&]() -> HRESULT {
        ComPtr<IDXGIFactory4> f;
        HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(f.GetAddressOf()));
        if (FAILED(hr)) return hr;
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = static_cast<UINT>(m.w), sd.Height = static_cast<UINT>(m.h);
        sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = kBuffers;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<IDXGISwapChain1> c1;
        if (FAILED(hr = f->CreateSwapChainForHwnd(g_renderer->dx12_command_queue(), g_w.hwnd, &sd, nullptr, nullptr, c1.GetAddressOf()))) return hr;
        (void)f->MakeWindowAssociation(g_w.hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
        if (FAILED(hr = c1.As(&g_w.chain))) return hr;
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = kBuffers;
        if (FAILED(hr = dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(g_w.rtvs.GetAddressOf())))) return hr;
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        hd.NumDescriptors = 1;
        if (FAILED(hr = dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(g_w.dsv.GetAddressOf())))) return hr;
        auto rtv = g_w.rtvs->GetCPUDescriptorHandleForHeapStart();
        for (auto& b : g_w.buffers) {
            if (FAILED(hr = g_w.chain->GetBuffer(static_cast<UINT>(&b - g_w.buffers), IID_PPV_ARGS(b.GetAddressOf())))) return hr;
            dev->CreateRenderTargetView(b.Get(), nullptr, rtv);
            rtv.ptr += dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        }
        // (ImGui's pipeline is made for a target with depth; it reads none)
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC dd{};
        dd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        dd.Width = sd.Width, dd.Height = sd.Height;
        dd.DepthOrArraySize = dd.MipLevels = 1;
        dd.Format = DXGI_FORMAT_D32_FLOAT;
        dd.SampleDesc.Count = 1;
        dd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE cv{};
        cv.Format = DXGI_FORMAT_D32_FLOAT;
        if (FAILED(hr = dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &dd, D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv, IID_PPV_ARGS(g_w.depth.GetAddressOf())))) return hr;
        dev->CreateDepthStencilView(g_w.depth.Get(), nullptr, g_w.dsv->GetCPUDescriptorHandleForHeapStart());
        g_w.allocators.resize(g_renderer->dx12_num_frames_in_flight());
        for (auto& a : g_w.allocators)
            if (FAILED(hr = dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(a.GetAddressOf())))) return hr;
        if (FAILED(hr = dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_w.allocators[0].Get(), nullptr, IID_PPV_ARGS(g_w.list.GetAddressOf())))) return hr;
        return g_w.list->Close();
    };
    if (const HRESULT hr = make(); FAILED(hr)) {
        log::error("second window: could not be made, hr=" + std::to_string(static_cast<long>(hr)));
        close();
        return false;
    }
    ShowWindow(g_w.hwnd, SW_SHOWNOACTIVATE);
    log::info("second window on monitor " + m.label);
    return true;
}

// The monitor it goes on: the one chosen, or another when the editor is on that one. w = 0: there is none.
monitors::Monitor wanted() {
    const auto all = monitors::list();
    if (all.size() < 2) return {};
    const std::string here = monitors::of_window(main_hwnd()).key;
    const auto& p = monitors::prefs();
    const monitors::Monitor* other = nullptr;
    for (const auto& m : all) {
        if (m.key == here) continue;
        if (m.key == p.second) return m;
        if (!other) other = &m;
    }
    return other ? *other : monitors::Monitor{};
}

void look_again() { g_look = 0, g_failed = false; }

void set_corner(const ImVec2& pos, const ImVec2& size) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    vp->Pos = vp->WorkPos = pos;
    vp->Size = vp->WorkSize = size;
}

} // namespace

void init(GLFWwindow* main, gfx::dx12::HelloO3dRenderer& renderer, ID3D12DescriptorHeap* ui_textures) {
    g_main = main, g_renderer = &renderer, g_textures = ui_textures;
    look_again();
}
void shutdown() {
    close();
    forget_view(g_renderer);
    g_main = nullptr, g_renderer = nullptr, g_textures = nullptr;
}
bool possible() { return g_renderer != nullptr; }
bool on() { return g_w.hwnd != nullptr; }
bool tools() { return on() && monitors::prefs().put != monitors::Put::View; }
bool view() { return on() && monitors::prefs().put != monitors::Put::Tools; }
bool& view_window() { return g_view_window; }

void begin_frame() {
    if (!possible()) return;
    const HWND mh = main_hwnd();
    const bool want = monitors::prefs().second_on;
    if (!want) {
        close();
        g_look = 0;
    } else if (--g_look <= 0 && !g_down && IsWindowVisible(mh) && !IsIconic(mh)) {
        g_look = 60;
        const auto m = wanted();
        const auto& a = g_w.at;
        if (on() && (m.key != a.key || m.x != a.x || m.y != a.y || m.w != a.w || m.h != a.h)) close(); // (unplugged, or the editor moved there)
        if (!on() && m.w > 0 && !g_failed) g_failed = !open(m);
    }
    static bool s_over = false;
    const auto over = [] {
        POINT p{};
        if (!on() || ui_auto_active() || !GetCursorPos(&p)) return false;
        if (g_down) return true;
        if (WindowFromPoint(p) != g_w.hwnd) return false;
        for (const int b : {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON})
            if (GetAsyncKeyState(b) & 0x8000) return false; // a drag of the other window passing over
        return true;
    }();
    if (!over) {
        if (s_over && ImGui::GetIO().MousePos.x >= kX - 4096.f) ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX); // (gone to neither)
        s_over = false;
        return;
    }
    s_over = true;
    POINT p{};
    GetCursorPos(&p);
    ScreenToClient(g_w.hwnd, &p);
    // (what the main window's backend says of a mouse outside it is not the place)
    ImGuiContext& g = *ImGui::GetCurrentContext();
    for (int i = g.InputEventsQueue.Size - 1; i >= 0; --i)
        if (g.InputEventsQueue[i].Type == ImGuiInputEventType_MousePos && g.InputEventsQueue[i].MousePos.PosX < kX - 4096.f)
            g.InputEventsQueue.erase(g.InputEventsQueue.Data + i);
    ImGui::GetIO().AddMousePosEvent(kX + static_cast<float>(p.x), static_cast<float>(p.y));
}

Area::Area(const bool there) {
    if (!there || !on()) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    if (vp->Pos.x >= kX) return; // already in one
    on_ = true;
    // (made with the main window's edges as their clip, whoever asks for them first)
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    (void)ImGui::GetBackgroundDrawList();
    keep_[0] = vp->Pos, keep_[1] = vp->Size, keep_[2] = vp->WorkPos, keep_[3] = vp->WorkSize;
    const ImVec2 size(static_cast<float>(g_w.at.w), static_cast<float>(g_w.at.h));
    set_corner(ImVec2(kX, 0.f), size);
    fg->PushClipRect(ImVec2(kX, 0.f), ImVec2(kX + size.x, size.y));
}
Area::~Area() {
    if (!on_) return;
    ImGui::GetForegroundDrawList()->PopClipRect();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    vp->Pos = keep_[0], vp->Size = keep_[1], vp->WorkPos = keep_[2], vp->WorkSize = keep_[3];
}

namespace {
constexpr float kTop = 46.f; // the bar with the tools' buttons, over the panels
// Both: the panels at the sides, no wider than on one monitor. Only the panels: half of it each.
float side_w(const float usual) {
    const float w = static_cast<float>(g_w.at.w);
    return view() ? (std::min)(usual, w * 0.3f) : w * 0.5f;
}
} // namespace
Rect left_panel() { return {ImVec2(kX, kTop), ImVec2(side_w(420.f), static_cast<float>(g_w.at.h) - kTop)}; }
Rect inspector() {
    const float w = side_w(340.f);
    return {ImVec2(kX + static_cast<float>(g_w.at.w) - w, kTop), ImVec2(w, static_cast<float>(g_w.at.h) - kTop)};
}
Rect view_area() {
    const float l = tools() ? left_panel().size.x : 0.f, r = tools() ? inspector().size.x : 0.f;
    const float t = tools() ? kTop : 0.f;
    return {ImVec2(kX + l, t), ImVec2(static_cast<float>(g_w.at.w) - l - r, static_cast<float>(g_w.at.h) - t)};
}

void backdrop() {
    if (!on()) return;
    const Area area(true);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::Begin("##second_back", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing);
    // (such a window made later goes behind the ones before it: the 3D view, made first, was painted over by this one)
    ImGui::BringWindowToDisplayBack(ImGui::GetCurrentWindow());
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void present() {
    if (!on() || !g_renderer || IsIconic(main_hwnd())) return;
    static std::chrono::steady_clock::time_point s_last;
    static std::uint32_t s_slot = ~0u;
    const auto now = std::chrono::steady_clock::now();
    const std::uint32_t slot = g_renderer->last_frame_slot();
    if (slot >= g_w.allocators.size() || (slot == s_slot && g_w.allocators.size() > 1)) return; // (no new picture: its lists may be running)
    if (now - s_last < std::chrono::milliseconds(7)) return; // (no monitor needs the 300 a second of a quiet map)
    const ImDrawData* all = ImGui::GetDrawData();
    if (!all || !all->Valid) return;
    s_last = now, s_slot = slot;

    ImDrawData dd = *all;
    dd.CmdLists.resize(0);
    dd.TotalVtxCount = dd.TotalIdxCount = 0;
    for (ImDrawList* l : all->CmdLists) {
        bool here = false;
        for (const ImDrawCmd& c : l->CmdBuffer) here = here || (c.ElemCount > 0 && c.ClipRect.z > kX);
        if (!here) continue;
        dd.CmdLists.push_back(l);
        dd.TotalVtxCount += l->VtxBuffer.Size, dd.TotalIdxCount += l->IdxBuffer.Size;
    }
    dd.CmdListsCount = dd.CmdLists.Size;
    dd.DisplayPos = ImVec2(kX, 0.f);
    dd.DisplaySize = ImVec2(static_cast<float>(g_w.at.w), static_cast<float>(g_w.at.h));

    ID3D12GraphicsCommandList* cl = g_w.list.Get();
    ID3D12CommandAllocator* al = g_w.allocators[slot].Get();
    if (FAILED(al->Reset()) || FAILED(cl->Reset(al, nullptr))) return;
    const UINT i = g_w.chain->GetCurrentBackBufferIndex();
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {g_w.buffers[i].Get(), 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
    cl->ResourceBarrier(1, &b);
    auto rtv = g_w.rtvs->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += static_cast<SIZE_T>(i) * g_renderer->dx12_device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const auto dsv = g_w.dsv->GetCPUDescriptorHandleForHeapStart();
    cl->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    const float black[] = {0.f, 0.f, 0.f, 1.f};
    cl->ClearRenderTargetView(rtv, black, 0, nullptr);
    cl->SetDescriptorHeaps(1, &g_textures);
    if (dd.TotalVtxCount > 0) ImGui_ImplDX12_RenderDrawData(&dd, cl);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    cl->ResourceBarrier(1, &b);
    if (FAILED(cl->Close())) return;
    g_renderer->submit_extra(cl);
    // (0: it does not make the editor wait for this monitor too)
    if (const HRESULT hr = g_w.chain->Present(0, 0); FAILED(hr)) {
        log::error("second window: present hr=" + std::to_string(static_cast<long>(hr)));
        g_failed = true;
        close();
    }
}

void menu() {
    auto& p = monitors::prefs();
    static std::vector<monitors::Monitor> s_all;
    static double s_at = -10.0;
    if (ImGui::GetTime() - s_at > 1.0) s_all = monitors::list(), s_at = ImGui::GetTime();
    const auto line = [](const char* t) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
        ImGui::SeparatorText(t);
        ImGui::PopStyleColor();
    };
    const auto shown = [](const monitors::Monitor& m) { return m.main ? m.label + "  " + i18n::tr_lit("(principal)") : m.label; };
    bool changed = false;
    if (view()) {
        ImGui::MenuItem(i18n::tr_lit("Segunda vista 3D"), i18n::tr_lit("segundo monitor"), true, false);
    } else {
        ImGui::MenuItem(i18n::tr_lit("Segunda vista 3D"), nullptr, &g_view_window, possible());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", i18n::tr_lit("Otra ventana del mapa con su propia cámara: desde arriba, de un lado o libre."));
    }
    if (!ImGui::BeginMenu(i18n::tr_lit("Monitores"))) return;
    line(i18n::tr_lit("Pantalla completa ahora en"));
    ImGui::PushID("full");
    for (const auto& m : s_all)
        if (ImGui::MenuItem(shown(m).c_str())) monitors::ask_full(m.key);
    ImGui::PopID();
    line(i18n::tr_lit("Al abrir el editor"));
    ImGui::PushID("open");
    if (ImGui::MenuItem(i18n::tr_lit("Donde lo ponga Windows"), nullptr, p.open.empty())) p.open.clear(), changed = true;
    for (const auto& m : s_all)
        if (ImGui::MenuItem(shown(m).c_str(), nullptr, p.open == m.key)) p.open = m.key, changed = true;
    changed |= ImGui::MenuItem(i18n::tr_lit("A pantalla completa, sin bordes"), nullptr, &p.open_full);
    ImGui::PopID();
    line(i18n::tr_lit("Segundo monitor"));
    ImGui::PushID("second");
    if (!possible()) {
        ImGui::TextDisabled("%s", i18n::tr_lit("Con OpenGL el editor usa un solo monitor: elegí DirectX 12 al iniciar."));
    } else if (s_all.size() < 2) {
        ImGui::TextDisabled("%s", i18n::tr_lit("Hay un solo monitor conectado."));
    }
    ImGui::BeginDisabled(!possible() || s_all.size() < 2);
    const auto put = [&](const char* name, const monitors::Put what) {
        if (ImGui::MenuItem(name, nullptr, p.second_on && p.put == what)) p.second_on = true, p.put = what, changed = true;
    };
    if (ImGui::MenuItem(i18n::tr_lit("Sin usar"), nullptr, !p.second_on)) p.second_on = false, changed = true;
    put(i18n::tr_lit("Herramientas"), monitors::Put::Tools);
    put(i18n::tr_lit("Segunda vista 3D"), monitors::Put::View);
    put(i18n::tr_lit("Herramientas y segunda vista 3D"), monitors::Put::Both);
    if (s_all.size() > 2 && ImGui::BeginMenu(i18n::tr_lit("Cuál"))) {
        if (ImGui::MenuItem(i18n::tr_lit("El que no usa el editor"), nullptr, p.second.empty())) p.second.clear(), changed = true;
        for (const auto& m : s_all)
            if (ImGui::MenuItem(shown(m).c_str(), nullptr, p.second == m.key)) p.second = m.key, changed = true;
        ImGui::EndMenu();
    }
    ImGui::EndDisabled();
    ImGui::PopID();
    if (changed) {
        monitors::save();
        look_again();
    }
    ImGui::EndMenu();
}

} // namespace omsi::ui::second
