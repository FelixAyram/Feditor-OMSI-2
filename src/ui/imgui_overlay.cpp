#include "omsi/path_utf8.hpp"
#include "third_party/imgui_gl3/imgui_impl_opengl3.h"
#include "gfx/gl/gl_mirror.hpp"
#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "ui/imgui_overlay.hpp"
#include "ui/speed_test.hpp"
#include "ui/second_window.hpp"
#include "ui/i18n.hpp"

#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "omsi/logger.hpp"
#include "omsi/main_thread_watchdog.hpp"
#include "omsi/options.hpp"

#include <GLFW/glfw3.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <fstream>
#include <atomic>
#include <chrono>
#include <thread>
#include <memory>
#include <vector>
#include <imgui_impl_dx12.h>
#include <imgui_impl_glfw.h>
#include "ui/detail/imgui_impl_win32.h"
#include "ui/theme.hpp"
#include "input/luna_camera.hpp"

#include <d3d12.h>
#include <wrl/client.h>

#include <filesystem>

namespace omsi::ui {
namespace {

// imgui.ini used to be relative to the CWD, so window layout (Opciones size, docks) was lost or differed
// whenever the exe was started from another folder. Keep it next to the exe like omsi_f4_editor.cfg.
void pin_imgui_ini_next_to_exe() {
    static std::string s_ini_path;
    s_ini_path = omsi::path_utf8((omsi::options::editor_ui_prefs_path().parent_path() / "imgui.ini"));
    ImGui::GetIO().IniFilename = s_ini_path.c_str();
}

// imgui.ini is written off the UI thread: ImGui wrote it from NewFrame 5 s after any window or table changed
// size, and with the side panel changing as the camera crossed tiles that was a file open + flush on the frame
// (35 % of the tile-crossing spikes). ImGui still reads it from disk once; after that we own the writes.
std::string g_ini_disk;
std::atomic<bool> g_ini_busy{false};
void ini_write_now(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (f) f.write(data.data(), static_cast<std::streamsize>(data.size()));
}
void ini_after_new_frame() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.IniFilename && GImGui && GImGui->SettingsLoaded) {
        g_ini_disk = io.IniFilename;
        io.IniFilename = nullptr;
    }
    if (!io.WantSaveIniSettings || g_ini_disk.empty() || g_ini_busy.load()) return;
    std::size_t n = 0;
    const char* d = ImGui::SaveIniSettingsToMemory(&n);
    io.WantSaveIniSettings = false;
    g_ini_busy = true;
    std::thread([path = g_ini_disk, data = std::string(d, n)] {
        ini_write_now(path, data);
        g_ini_busy = false;
    }).detach();
}
void ini_flush_on_shutdown() {
    if (g_ini_disk.empty() || !ImGui::GetCurrentContext()) return;
    for (int i = 0; i < 200 && g_ini_busy.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    std::size_t n = 0;
    const char* d = ImGui::SaveIniSettingsToMemory(&n);
    ini_write_now(g_ini_disk, std::string(d, n));
}

using Microsoft::WRL::ComPtr;

// Editor fonts: bundled cozy font (assets/ui/fonts/UI-*.ttf or Nunito-*.ttf) with a system
// Segoe UI fallback. Three weights so headers/titles read clearly.
ImFont* g_font_body = nullptr;
ImFont* g_font_strong = nullptr;
ImFont* g_font_title = nullptr;

// Glyphs the editor fonts lack (ñ is in them; Cyrillic, Greek, Hebrew, Arabic, symbols, Chinese, Japanese, Korean
// are not): Windows fonts merged behind each editor font. ImGui 1.92 loads glyphs on demand, so only the file bytes
// cost memory, and each file is read once and shared by the three fonts.
std::vector<std::unique_ptr<std::vector<char>>> g_fallback_font_blobs;
void load_fallback_font_blobs() {
    if (!g_fallback_font_blobs.empty()) return;
    wchar_t win[MAX_PATH]{};
    const UINT n = GetWindowsDirectoryW(win, MAX_PATH);
    const std::filesystem::path fonts = (n > 0 && n < MAX_PATH) ? std::filesystem::path(win) / L"Fonts"
                                                                : std::filesystem::path(L"C:\\Windows\\Fonts");
    const wchar_t* files[] = {L"segoeui.ttf", L"seguisym.ttf", L"msyh.ttc", L"malgun.ttf", L"Nirmala.ttc", L"Nirmala.ttf",
                              // Thai, Lao, Khmer; Burmese; Tibetan; Ethiopic and West Africa; Georgian, Armenian; Cherokee and
                              // Canada's; Mongolian; Maldives; Tai Le, New Tai Lue; Yi; Javanese; Phags-pa; the old ones
                              L"LeelawUI.ttf", L"mmrtext.ttf", L"himalaya.ttf", L"ebrima.ttf", L"sylfaen.ttf", L"gadugi.ttf", L"monbaiti.ttf",
                              L"mvboli.ttf", L"taile.ttf", L"ntailu.ttf", L"msyi.ttf", L"javatext.ttf", L"phagspa.ttf", L"seguihis.ttf"};
    for (const wchar_t* f : files) {
        std::ifstream in(fonts / f, std::ios::binary);
        if (!in) continue;
        auto blob = std::make_unique<std::vector<char>>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (blob->size() < 1024) continue;
        g_fallback_font_blobs.push_back(std::move(blob));
    }
    log::info("ImGui fallback fonts: " + std::to_string(g_fallback_font_blobs.size()));
}
// The ideographs Chinese and Japanese share have other shapes in each: in Japanese a Japanese font goes before msyh.
bool g_fonts_japanese = false;
std::vector<char>* japanese_font_blob() {
    static std::vector<char> s_blob;
    static bool s_tried = false;
    if (!s_tried) {
        s_tried = true;
        wchar_t win[MAX_PATH]{};
        const UINT n = GetWindowsDirectoryW(win, MAX_PATH);
        const std::filesystem::path fonts = (n > 0 && n < MAX_PATH) ? std::filesystem::path(win) / L"Fonts" : std::filesystem::path(L"C:\\Windows\\Fonts");
        for (const wchar_t* f : {L"YuGothR.ttc", L"YuGothM.ttc", L"meiryo.ttc", L"msgothic.ttc"}) {
            std::ifstream in(fonts / f, std::ios::binary);
            if (!in) continue;
            s_blob.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (s_blob.size() >= 1024) break;
            s_blob.clear();
        }
    }
    return s_blob.empty() ? nullptr : &s_blob;
}
void merge_fallback_fonts(float size) {
    ImGuiIO& io = ImGui::GetIO();
    if (g_fonts_japanese)
        if (auto* jp = japanese_font_blob()) {
            ImFontConfig cfg;
            cfg.MergeMode = true;
            cfg.FontDataOwnedByAtlas = false;
            io.Fonts->AddFontFromMemoryTTF(jp->data(), static_cast<int>(jp->size()), size, &cfg);
        }
    for (auto& b : g_fallback_font_blobs) {
        ImFontConfig cfg;
        cfg.MergeMode = true;
        cfg.FontDataOwnedByAtlas = false; // shared, kept alive in g_fallback_font_blobs
        io.Fonts->AddFontFromMemoryTTF(b->data(), static_cast<int>(b->size()), size, &cfg);
    }
}

void load_editor_font_set() {
    ImGuiIO& io = ImGui::GetIO();
    load_fallback_font_blobs();
    auto add = [&](const char* path, float size) -> ImFont* {
        if (!path || !path[0]) return nullptr;
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return nullptr;
        ImFont* f = io.Fonts->AddFontFromFileTTF(path, size, nullptr, nullptr);
        if (f) log::info(std::string("ImGui font: ") + path);
        return f;
    };
    const char* roots[] = {"", "../", "../../",
#ifdef OMSI_F4_SOURCE_DIR
                           OMSI_F4_SOURCE_DIR "/",
#endif
    };
    auto add_rel = [&](const char* rel, float size) -> ImFont* {
        // beside the .exe first (started from a shortcut the working folder is elsewhere)
        {
            wchar_t exe_buf[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
            const auto p = std::filesystem::path(exe_buf).parent_path() / rel;
            const auto u8 = p.u8string();
            if (ImFont* f = add(std::string(u8.begin(), u8.end()).c_str(), size)) return f;
        }
        for (const char* r : roots) {
            if (ImFont* f = add((std::string(r) + rel).c_str(), size)) return f;
        }
        return nullptr;
    };
    g_font_body = add_rel("assets/ui/fonts/UI-Regular.ttf", 16.f);
    if (!g_font_body) g_font_body = add_rel("assets/ui/fonts/Nunito-Regular.ttf", 16.f);
    if (!g_font_body) g_font_body = add("C:/Windows/Fonts/segoeui.ttf", 16.f);
    if (!g_font_body) g_font_body = io.Fonts->AddFontDefault();
    merge_fallback_fonts(16.f); // merges into the font just added
    g_font_strong = add_rel("assets/ui/fonts/UI-SemiBold.ttf", 16.f);
    if (!g_font_strong) g_font_strong = add_rel("assets/ui/fonts/Nunito-SemiBold.ttf", 16.f);
    if (!g_font_strong) g_font_strong = add("C:/Windows/Fonts/seguisb.ttf", 16.f);
    if (g_font_strong) merge_fallback_fonts(16.f);
    g_font_title = add_rel("assets/ui/fonts/UI-Bold.ttf", 18.f);
    if (!g_font_title) g_font_title = add_rel("assets/ui/fonts/Nunito-Bold.ttf", 18.f);
    if (!g_font_title) g_font_title = add("C:/Windows/Fonts/segoeuib.ttf", 18.f);
    if (g_font_title) merge_fallback_fonts(18.f);
    io.FontDefault = g_font_body;
    if (!g_font_strong) g_font_strong = g_font_body;
    if (!g_font_title) g_font_title = g_font_strong;
}

// The three fonts once with the usual order behind them and, from the first time the interface is in Japanese, once
// more with a Japanese font in front: changing the language changes the set (between frames; none is ever removed).
struct FontSet {
    ImFont *body = nullptr, *strong = nullptr, *title = nullptr;
};
FontSet g_font_sets[2];
ImGuiContext* g_font_sets_of = nullptr;
void use_font_set(bool japanese) {
    g_fonts_japanese = japanese;
    FontSet& s = g_font_sets[japanese ? 1 : 0];
    if (!s.body) {
        load_editor_font_set();
        s = {g_font_body, g_font_strong, g_font_title};
        return;
    }
    g_font_body = s.body, g_font_strong = s.strong, g_font_title = s.title;
    ImGui::GetIO().FontDefault = s.body;
}
bool wants_japanese_fonts() { return i18n::language() == i18n::Lang::Ja; }
void try_load_editor_font() { // a new context
    g_font_sets[0] = g_font_sets[1] = {};
    g_font_sets_of = ImGui::GetCurrentContext();
    use_font_set(wants_japanese_fonts());
}
void follow_language_fonts() { // before a frame
    if (ImGui::GetCurrentContext() == g_font_sets_of && wants_japanese_fonts() != g_fonts_japanese) use_font_set(wants_japanese_fonts());
}

struct Dx12UiHeap {
    ComPtr<ID3D12DescriptorHeap> srv_heap;
    D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu{};
    std::uint32_t srv_stride = 0;
    int srv_next = 0;
};

Dx12UiHeap* g_srv_heap = nullptr;
constexpr int kImguiSrvCapacity = 256;

void imgui_srv_alloc(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu,
                     D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu) {
    if (!g_srv_heap || g_srv_heap->srv_next >= kImguiSrvCapacity) return;
    const int slot = g_srv_heap->srv_next++;
    out_cpu->ptr = g_srv_heap->srv_cpu.ptr + static_cast<SIZE_T>(slot) * g_srv_heap->srv_stride;
    out_gpu->ptr = g_srv_heap->srv_gpu.ptr + static_cast<SIZE_T>(slot) * g_srv_heap->srv_stride;
}

void imgui_srv_free(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE) {}

// ---- UI polish layer (every window, popup and menu, without touching them one by one) ----
// Motion and feedback as modern design systems recommend (150-250 ms, ease-out, subtle): windows fade + slide in
// when they appear, a soft drop shadow under each window, an accent ripple where a control is clicked, and a soft
// click sound for controls / menus opening. Runs after the frame is built, before ImGui::Render().
std::function<void(int)> g_ui_sound_hook;
bool g_ui_anim_on = true;
bool g_ui_sound_on = true;

float ease_out_cubic(float t) {
    t = (std::clamp)(t, 0.f, 1.f);
    const float u = 1.f - t;
    return 1.f - u * u * u;
}

void ui_polish_frame() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx) return;
    ImGuiContext& g = *ctx;
    const double now = g.Time;
    static std::unordered_map<ImGuiID, double> s_appear;
    static std::unordered_set<ImGuiID> s_prev;
    std::unordered_set<ImGuiID> cur;
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const ImU32 accent = ImGui::GetColorU32(theme::rgb(theme::accent));
    bool popup_opened = false;
    // ImGui's implicit "Debug##Default" window (60,60 400x400) shows whenever something is drawn outside a window
    // (with Hide UI editor on, a translucent box with a drop shadow at the top left): the editor never uses it
    if (ImGuiWindow* dw = ImGui::FindWindowByName("Debug##Default")) dw->Hidden = true;
    for (ImGuiWindow* w : g.Windows) {
        if (!w || !w->Active || w->Hidden) continue;
        if (w->Flags & ImGuiWindowFlags_ChildWindow) continue; // moved with their root
        cur.insert(w->ID);
        const bool fresh = !s_prev.count(w->ID);
        if (fresh) {
            s_appear[w->ID] = now;
            if ((w->Flags & ImGuiWindowFlags_Popup) && !(w->Flags & ImGuiWindowFlags_Tooltip)) popup_opened = true;
        }
        const bool tooltip = (w->Flags & ImGuiWindowFlags_Tooltip) != 0;
        const bool popup = (w->Flags & ImGuiWindowFlags_Popup) != 0;
        // shadows only under things that float (popups, menus, tooltips, movable windows): the docked panels sit
        // flush with each other and their shadow showed as a stray band over the 3D view
        const bool floating = popup || tooltip || !(w->Flags & ImGuiWindowFlags_NoMove);
        const bool has_bg = floating && !(w->Flags & ImGuiWindowFlags_NoBackground) && w->Size.x > 24.f &&
                            w->Size.y > 18.f && !w->Collapsed && w->HiddenFramesCanSkipItems == 0 &&
                            w->HiddenFramesCannotSkipItems == 0;
        // soft drop shadow (behind every window: the background list draws first)
        if (has_bg && g_ui_anim_on) {
            const float r = g.Style.WindowRounding;
            const ImVec2 a = w->Pos, b = ImVec2(w->Pos.x + w->Size.x, w->Pos.y + w->Size.y);
            const int layers = tooltip ? 3 : 6;
            for (int i = layers; i >= 1; --i) {
                const float grow = static_cast<float>(i) * 2.2f;
                const float alpha = (tooltip ? 0.05f : 0.045f) * (1.f - static_cast<float>(i - 1) / layers);
                bg->AddRectFilled(ImVec2(a.x - grow, a.y - grow + 3.f), ImVec2(b.x + grow, b.y + grow + 5.f),
                                  IM_COL32(0, 0, 0, static_cast<int>(alpha * 255.f)), r + grow);
            }
        }
        // appear: fade + short slide up (its children too)
        if (!g_ui_anim_on) continue;
        const double dur = tooltip ? 0.10 : (popup ? 0.13 : 0.18);
        const auto it = s_appear.find(w->ID);
        const float t = it == s_appear.end() ? 1.f : static_cast<float>((now - it->second) / dur);
        if (t >= 1.f) continue;
        const float e = ease_out_cubic(t);
        const float dy = tooltip ? 0.f : (1.f - e) * (popup ? 4.f : 7.f);
        for (ImGuiWindow* cw : g.Windows) {
            if (!cw || !cw->Active || cw->RootWindow != w || !cw->DrawList) continue;
            auto& vb = cw->DrawList->VtxBuffer;
            for (int vi = 0; vi < vb.Size; ++vi) {
                ImDrawVert& v = vb[vi];
                const ImU32 al = (v.col >> IM_COL32_A_SHIFT) & 0xFF;
                v.col = (v.col & ~IM_COL32_A_MASK) | (static_cast<ImU32>(static_cast<float>(al) * e) << IM_COL32_A_SHIFT);
                v.pos.y += dy;
            }
        }
    }
    s_prev.swap(cur);
    if (s_appear.size() > 512) {
        for (auto it = s_appear.begin(); it != s_appear.end();)
            it = s_prev.count(it->first) ? std::next(it) : s_appear.erase(it);
    }
    // click: ripple at the cursor, clipped to the window clicked, + a soft click sound on controls
    struct Ripple {
        ImVec2 p;
        double t0;
        ImVec2 c0, c1;
    };
    static std::vector<Ripple> s_rip;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && g.HoveredWindow) {
        const bool on_control = g.HoveredId != 0 || g.ActiveId != 0;
        if (on_control && g_ui_anim_on) {
            const ImRect clip = g.HoveredWindow->InnerClipRect;
            s_rip.push_back({ImGui::GetMousePos(), now, clip.Min, clip.Max});
            if (s_rip.size() > 8) s_rip.erase(s_rip.begin());
        }
        if (on_control && g_ui_sound_on && g_ui_sound_hook) g_ui_sound_hook(0);
    }
    if (popup_opened && g_ui_sound_on && g_ui_sound_hook) g_ui_sound_hook(1);
    if (!s_rip.empty()) {
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        for (auto it = s_rip.begin(); it != s_rip.end();) {
            const float t = static_cast<float>((now - it->t0) / 0.38);
            if (t >= 1.f) {
                it = s_rip.erase(it);
                continue;
            }
            const float e = ease_out_cubic(t);
            fg->PushClipRect(it->c0, it->c1, true);
            const ImU32 col = (accent & ~IM_COL32_A_MASK) | (static_cast<ImU32>((1.f - e) * 90.f) << IM_COL32_A_SHIFT);
            fg->AddCircleFilled(it->p, 6.f + 30.f * e, col, 32);
            fg->PopClipRect();
            ++it;
        }
    }
}

// ---- UI automation (OMSI_UI_SCRIPT=<file>, OMSI_UI_SHOTS=<dir>) ----
// Drives the editor's own ImGui with synthetic mouse / key events and saves screenshots, so the UI can be reviewed
// without touching the desktop. The real mouse is ignored while a script runs. Script, one command per line:
//   wait <sec> | waitwin <window name> [timeout] | move [@Window] x y | click [@Window] x y | rclick [@Window] x y
//   dblclick [@Window] x y | scroll [@Window] x y dy | key <Escape|Enter|Tab|Up|Down|Left|Right|F1..F12|A..Z>
//   down x y | up x y | wander x y sec |
//   type <text> | shot <label> | dump <file> | quit        (# = comment; @Window: coords relative to that window)
struct UiAutoStep {
    std::string op, win, text;
    float x = 0.f, y = 0.f, v = 0.f;
};
std::vector<UiAutoStep> g_auto;
std::size_t g_auto_i = 0;
bool g_auto_on = false;
bool g_auto_init = false;
double g_auto_t0 = -1.0;
int g_auto_phase = 0;
ImVec2 g_auto_mouse(-1.f, -1.f);
std::filesystem::path g_auto_dir = "ui_shots";
std::function<void(const std::filesystem::path&)> g_auto_shot_hook;
std::function<void()> g_auto_quit_hook;
HWND g_auto_hwnd = nullptr;
bool g_auto_vk[256]{}; // the keys the script holds down
// The 3D view reads its buttons from GLFW: give its window the same press / release the script gives ImGui.
void ui_auto_view_button(int btn, bool down) {
    if (!g_auto_hwnd) g_auto_hwnd = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
    if (!g_auto_hwnd) return;
    const LPARAM lp = MAKELPARAM(static_cast<int>(g_auto_mouse.x), static_cast<int>(g_auto_mouse.y));
    if (btn == 2) PostMessageW(g_auto_hwnd, down ? WM_MBUTTONDOWN : WM_MBUTTONUP, down ? MK_MBUTTON : 0, lp);
    else if (btn == 1) PostMessageW(g_auto_hwnd, down ? WM_RBUTTONDOWN : WM_RBUTTONUP, down ? MK_RBUTTON : 0, lp);
    else PostMessageW(g_auto_hwnd, down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0, lp);
}

// One script line as a step (false: empty or a comment).
bool ui_auto_parse(std::string line, UiAutoStep& s) {
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        std::size_t p = line.find_first_not_of(" \t");
        if (p == std::string::npos || line[p] == '#') return false;
        line = line.substr(p);
        const std::size_t sp1 = line.find(' ');
        s.op = line.substr(0, sp1);
        std::string rest = sp1 == std::string::npos ? std::string() : line.substr(sp1 + 1);
        if (s.op == "type" || s.op == "shot" || s.op == "dump" || s.op == "key" || s.op.compare(0, 2, "vk") == 0) {
            s.text = rest;
        } else if (s.op == "waitwin") {
            // name may contain spaces; optional trailing timeout number
            const std::size_t ls = rest.find_last_of(' ');
            s.v = 30.f;
            if (ls != std::string::npos) {
                char* e = nullptr;
                const float t = std::strtof(rest.c_str() + ls + 1, &e);
                if (e && *e == 0 && t > 0.f) {
                    s.v = t;
                    rest = rest.substr(0, ls);
                }
            }
            s.text = rest;
        } else {
            if (!rest.empty() && rest[0] == '@') {
                // @Window name may contain spaces: it ends at the first token that parses as a number
                std::size_t q = 1;
                std::string name;
                while (q < rest.size()) {
                    std::size_t e = rest.find(' ', q);
                    if (e == std::string::npos) e = rest.size();
                    const std::string tok = rest.substr(q, e - q);
                    char* endp = nullptr;
                    std::strtof(tok.c_str(), &endp);
                    if (!tok.empty() && endp && *endp == 0 && !name.empty()) break;
                    name += (name.empty() ? "" : " ") + tok;
                    q = e + 1;
                }
                s.win = name;
                rest = q < rest.size() ? rest.substr(q) : std::string();
            }
            std::sscanf(rest.c_str(), "%f %f %f", &s.x, &s.y, &s.v);
            if (s.op == "wait") s.v = s.x;
        }
    }
    return true;
}

void ui_auto_load() {
    g_auto_init = true;
    const char* sp = std::getenv("OMSI_UI_SCRIPT");
    if (!sp || !*sp) return;
    if (const char* d = std::getenv("OMSI_UI_SHOTS"); d && *d) g_auto_dir = std::filesystem::u8path(d);
    std::ifstream in(std::filesystem::u8path(sp));
    std::string line;
    while (std::getline(in, line)) {
        UiAutoStep s;
        if (ui_auto_parse(line, s)) g_auto.push_back(std::move(s));
    }
    g_auto_on = !g_auto.empty();
    if (g_auto_on) {
        std::error_code ec;
        std::filesystem::create_directories(g_auto_dir, ec);
        log::info("UI automation: " + std::to_string(g_auto.size()) + " steps -> " + omsi::path_utf8(g_auto_dir));
    }
}

ImGuiKey ui_auto_key(const std::string& k) {
    if (k == "Escape") return ImGuiKey_Escape;
    if (k == "Enter") return ImGuiKey_Enter;
    if (k == "Tab") return ImGuiKey_Tab;
    if (k == "Up") return ImGuiKey_UpArrow;
    if (k == "Down") return ImGuiKey_DownArrow;
    if (k == "Left") return ImGuiKey_LeftArrow;
    if (k == "Right") return ImGuiKey_RightArrow;
    if (k == "Backspace") return ImGuiKey_Backspace;
    if (k == "Space") return ImGuiKey_Space;
    if (k.size() >= 2 && k[0] == 'F') {
        const int n = std::atoi(k.c_str() + 1);
        if (n >= 1 && n <= 12) return static_cast<ImGuiKey>(ImGuiKey_F1 + n - 1);
    }
    if (k.size() == 1 && k[0] >= 'A' && k[0] <= 'Z') return static_cast<ImGuiKey>(ImGuiKey_A + (k[0] - 'A'));
    return ImGuiKey_None;
}

bool ui_auto_point(const UiAutoStep& s, ImVec2& out) {
    out = ImVec2(s.x, s.y);
    if (s.win.empty()) return true;
    ImGuiWindow* w = ImGui::FindWindowByName(s.win.c_str());
    if (!w) return false;
    out = ImVec2(w->Pos.x + s.x + (s.x < 0.f ? w->Size.x : 0.f), w->Pos.y + s.y + (s.y < 0.f ? w->Size.y : 0.f));
    return true;
}

void ui_auto_dump(const std::string& file) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    std::ofstream o(g_auto_dir / std::filesystem::u8path(file));
    o << "display " << g.IO.DisplaySize.x << " " << g.IO.DisplaySize.y << "\n";
    for (ImGuiWindow* w : g.Windows) {
        if (!w || !w->Active) continue;
        o << (w->ParentWindow ? "  child " : "window ") << w->Name << " | pos " << w->Pos.x << " " << w->Pos.y
          << " | size " << w->Size.x << " " << w->Size.y << (w->Hidden ? " | hidden" : "") << "\n";
    }
}

// Called before ImGui::NewFrame(): drops the real mouse and injects the script's events for this frame.
void ui_auto_frame() {
    if (!g_auto_init) ui_auto_load();
    if (!g_auto_on) return;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiIO& io = g.IO;
    for (int i = g.InputEventsQueue.Size - 1; i >= 0; --i) {
        const ImGuiInputEventType t = g.InputEventsQueue[i].Type;
        if (t == ImGuiInputEventType_MousePos || t == ImGuiInputEventType_MouseButton ||
            t == ImGuiInputEventType_MouseWheel || t == ImGuiInputEventType_Focus)
            g.InputEventsQueue.erase(g.InputEventsQueue.Data + i);
    }
    io.AddFocusEvent(true);
    if (g_auto_mouse.x >= 0.f) {
        io.AddMousePosEvent(g_auto_mouse.x, g_auto_mouse.y);
        input::set_test_cursor(g_auto_mouse.x, g_auto_mouse.y);
    }
    if (g_auto_i >= g_auto.size()) return;
    const double now = ImGui::GetTime();
    const UiAutoStep& s = g_auto[g_auto_i];
    auto next = [&] {
        ++g_auto_i;
        g_auto_phase = 0;
        g_auto_t0 = -1.0;
    };
    static ImVec2 glide_from;
    if (g_auto_t0 < 0.0) {
        g_auto_t0 = now;
        glide_from = g_auto_mouse;
        static const bool told = std::getenv("OMSI_UI_SCRIPT_TIMES") != nullptr; // when each step began (recordings)
        if (told) {
            ImVec2 p(s.x, s.y);
            if (!s.win.empty()) (void)ui_auto_point(s, p);
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            log::info("ui_step " + std::to_string(g_auto_i) + " " + std::to_string(ms) + " " + s.op + " " + std::to_string(p.x) + " " + std::to_string(p.y) + " " + std::to_string(s.v) + " " + s.text);
        }
    }
    const double el = now - g_auto_t0;
    if (s.op == "wait") {
        if (el >= s.v) next();
    } else if (s.op == "glide") { // glide x y sec: the pointer goes there as a hand would
        ImVec2 p;
        if (!ui_auto_point(s, p)) {
            if (el > 5.0) next();
            return;
        }
        const float t = s.v > 0.f ? (std::min)(1.f, static_cast<float>(el) / s.v) : 1.f, k = t * t * (3.f - 2.f * t);
        g_auto_mouse = ImVec2(glide_from.x + (p.x - glide_from.x) * k, glide_from.y + (p.y - glide_from.y) * k);
        io.AddMousePosEvent(g_auto_mouse.x, g_auto_mouse.y);
        if (t >= 1.f) next();
    } else if (s.op == "waitwin") {
        ImGuiWindow* w = ImGui::FindWindowByName(s.text.c_str());
        if ((w && w->Active && el > 0.5) || el >= s.v) next();
    } else if (s.op == "move" || s.op == "click" || s.op == "rclick" || s.op == "dblclick" || s.op == "scroll") {
        ImVec2 p;
        if (!ui_auto_point(s, p)) {
            if (el > 5.0) next(); // window never showed up: skip
            return;
        }
        const int btn = s.op == "rclick" ? 1 : 0;
        g_auto_mouse = p;
        io.AddMousePosEvent(p.x, p.y);
        // hover a few frames first so the widget under the cursor is the hovered one, then press / release
        if (s.op == "move") {
            if (++g_auto_phase > 3) next();
        } else if (s.op == "scroll") {
            if (++g_auto_phase == 3) io.AddMouseWheelEvent(0.f, s.v);
            if (g_auto_phase > 4) next();
        } else {
            ++g_auto_phase;
            if (g_auto_phase == 3 || (s.op == "dblclick" && g_auto_phase == 5)) io.AddMouseButtonEvent(btn, true), ui_auto_view_button(btn, true);
            // (a click is held two frames: with a slow one the press and the release came in the same poll and the 3D view saw neither)
            if (g_auto_phase == (s.op == "dblclick" ? 4 : 5) || (s.op == "dblclick" && g_auto_phase == 6)) io.AddMouseButtonEvent(btn, false), ui_auto_view_button(btn, false);
            if (g_auto_phase > (s.op == "dblclick" ? 7 : 6)) next();
        }
    } else if (s.op == "down" || s.op == "up" || s.op == "mdown" || s.op == "mup" || s.op == "rdown" || s.op == "rup") { // press and hold / let go at a point (drags: down, move..., up)
        ImVec2 p;
        if (!ui_auto_point(s, p)) return next();
        g_auto_mouse = p;
        io.AddMousePosEvent(p.x, p.y);
        if (++g_auto_phase == 3) {
            const int btn = s.op[0] == 'm' ? 2 : s.op[0] == 'r' ? 1 : 0;
            const bool press = s.op.back() == 'n';
            io.AddMouseButtonEvent(btn, press), ui_auto_view_button(btn, press);
        }
        if (g_auto_phase > 4) next();
    } else if (s.op == "wander") { // wander x y sec: the pointer circles the point (hover cost)
        const float a = static_cast<float>(el) * 0.9f;
        const float r = 90.f + 160.f * std::abs(std::sin(static_cast<float>(el) * 0.37f));
        g_auto_mouse = ImVec2(s.x + std::cos(a) * r * 1.6f, s.y + std::sin(a) * r);
        if (el >= s.v) next();
    } else if (s.op == "key") {
        const ImGuiKey k = ui_auto_key(s.text);
        ++g_auto_phase;
        if (g_auto_phase == 1 && k != ImGuiKey_None) io.AddKeyEvent(k, true);
        if (g_auto_phase == 2 && k != ImGuiKey_None) io.AddKeyEvent(k, false);
        if (g_auto_phase > 3) next();
    } else if (s.op == "vk" || s.op == "vkdown" || s.op == "vkup") {
        // keys for the 3D shortcuts ("vk shift+A", "vk 3", "vkdown ctrl"): what async_key answers, and the window's messages
        std::vector<BYTE> keys;
        std::string part;
        for (const char c : s.text + "+") {
            if (c != '+') {
                part += c;
                continue;
            }
            BYTE k = 0;
            if (part == "shift") k = VK_SHIFT;
            else if (part == "ctrl") k = VK_CONTROL;
            else if (part == "alt") k = VK_MENU;
            else if (part == "tab") k = VK_TAB;
            else if (part == "enter") k = VK_RETURN;
            else if (part == "esc") k = VK_ESCAPE;
            else if (part == "back") k = VK_BACK;
            else if (part == "del") k = VK_DELETE;
            else if (part == "left") k = VK_LEFT;
            else if (part == "right") k = VK_RIGHT;
            else if (part == ".") k = VK_OEM_PERIOD;
            else if (part == "-") k = VK_OEM_MINUS;
            else if (part == "num/") k = VK_DIVIDE;
            else if (part == "num*") k = VK_MULTIPLY;
            else if (part == "num-") k = VK_SUBTRACT;
            else if (part.size() == 4 && part.compare(0, 3, "num") == 0) k = static_cast<BYTE>(VK_NUMPAD0 + (part[3] - '0'));
            else if (part.size() > 1 && part[0] == 'F') k = static_cast<BYTE>(VK_F1 + std::atoi(part.c_str() + 1) - 1);
            else if (part.size() == 1) k = static_cast<BYTE>(std::toupper(static_cast<unsigned char>(part[0])));
            if (k) keys.push_back(k);
            part.clear();
        }
        ++g_auto_phase;
        const auto send = [](BYTE k, bool up) {
            g_auto_vk[k] = !up;
            if (!g_auto_hwnd) g_auto_hwnd = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
            const LPARAM scan = (static_cast<LPARAM>(MapVirtualKeyW(k, MAPVK_VK_TO_VSC)) << 16) | (k == VK_LEFT || k == VK_RIGHT ? 0x01000000 : 0);
            PostMessageW(g_auto_hwnd, up ? WM_KEYUP : WM_KEYDOWN, k, up ? (scan | 0xC0000001) : (scan | 1));
        };
        if (g_auto_phase == 1 && s.op != "vkup") for (const BYTE k : keys) send(k, false);
        if (g_auto_phase == 6 && s.op != "vkdown") for (auto it = keys.rbegin(); it != keys.rend(); ++it) send(*it, true);
        if (g_auto_phase > 9) next();
    } else if (s.op == "type") {
        io.AddInputCharactersUTF8(s.text.c_str());
        next();
    } else if (s.op == "shot") {
        if (g_auto_phase++ == 0 && g_auto_shot_hook) g_auto_shot_hook(g_auto_dir / std::filesystem::u8path(s.text + ".bmp"));
        if (g_auto_phase > 3) next();
    } else if (s.op == "dump") {
        if (g_auto_phase++ == 1) ui_auto_dump(s.text); // after one built frame
        if (g_auto_phase > 2) next();
    } else if (s.op == "quit") {
        if (g_auto_quit_hook) g_auto_quit_hook();
        next();
    } else {
        next();
    }
}

// Cozy "warm coffee" theme: warm neutrals, ONE amber accent, sage for selection/success.
// Colours/spacing come from ui/theme.hpp so the whole editor shares one palette.
void apply_editor_theme() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = theme::rounding;
    style.ChildRounding = theme::rounding - 1.f;
    style.FrameRounding = 8.f;
    style.PopupRounding = theme::rounding;
    style.ScrollbarRounding = 8.f;
    style.GrabRounding = 8.f;
    style.TabRounding = 8.f;
    style.WindowPadding = ImVec2(12.f, 10.f);
    style.FramePadding = ImVec2(theme::pad_x, theme::pad_y);
    style.ItemSpacing = ImVec2(theme::gap_x, theme::gap_y);
    style.ItemInnerSpacing = ImVec2(theme::inner_x, theme::inner_y);
    style.CellPadding = ImVec2(theme::cell_x, theme::cell_y);
    style.IndentSpacing = theme::indent;
    style.ScrollbarSize = theme::scrollbar;
    style.GrabMinSize = theme::grab;
    style.WindowBorderSize = 1.f;
    style.ChildBorderSize = 1.f;
    style.PopupBorderSize = 1.f;
    style.FrameBorderSize = 1.f; // hairline outline: unchecked boxes / empty fields stay visible on dark panels
    style.DisabledAlpha = 0.55f;
    style.SeparatorTextBorderSize = 1.f;
    style.SeparatorTextPadding = ImVec2(10.f, 4.f);
    style.CircleTessellationMaxError = 0.30f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = theme::rgb(theme::text);
    c[ImGuiCol_TextDisabled] = theme::rgb(theme::disabled);
    c[ImGuiCol_WindowBg] = theme::rgb(theme::base, 0.96f);
    c[ImGuiCol_ChildBg] = theme::rgb(theme::mantle, 0.80f);
    c[ImGuiCol_PopupBg] = theme::rgb(theme::mantle, 0.98f);
    c[ImGuiCol_Border] = theme::rgb(theme::line, 0.90f);
    c[ImGuiCol_BorderShadow] = theme::rgb(0x000000, 0.f);
    c[ImGuiCol_FrameBg] = theme::rgb(theme::surface, 0.95f);
    c[ImGuiCol_FrameBgHovered] = theme::rgb(theme::surface_hi, 1.f);
    c[ImGuiCol_FrameBgActive] = theme::rgb(theme::accent, 0.30f);
    c[ImGuiCol_TitleBg] = theme::rgb(theme::crust);
    c[ImGuiCol_TitleBgActive] = theme::rgb(theme::mantle);
    c[ImGuiCol_TitleBgCollapsed] = theme::rgb(theme::crust, 0.80f);
    c[ImGuiCol_MenuBarBg] = theme::rgb(theme::mantle);
    c[ImGuiCol_ScrollbarBg] = theme::rgb(theme::crust, 0.65f);
    c[ImGuiCol_ScrollbarGrab] = theme::rgb(theme::surface_hi);
    c[ImGuiCol_ScrollbarGrabHovered] = theme::rgb(theme::accent, 0.75f);
    c[ImGuiCol_ScrollbarGrabActive] = theme::rgb(theme::accent);
    c[ImGuiCol_CheckMark] = theme::rgb(theme::accent);
    c[ImGuiCol_SliderGrab] = theme::rgb(theme::accent);
    c[ImGuiCol_SliderGrabActive] = theme::rgb(theme::accent_hi);
    c[ImGuiCol_Button] = theme::rgb(theme::surface, 0.95f);
    c[ImGuiCol_ButtonHovered] = theme::rgb(theme::accent, 0.30f);
    c[ImGuiCol_ButtonActive] = theme::rgb(theme::accent, 0.55f);
    // headers / selected rows: a hint of the accent (the sage made every collapsing header green)
    c[ImGuiCol_Header] = theme::rgb(theme::accent, 0.16f);
    c[ImGuiCol_HeaderHovered] = theme::rgb(theme::accent, 0.26f);
    c[ImGuiCol_HeaderActive] = theme::rgb(theme::accent, 0.36f);
    c[ImGuiCol_Separator] = theme::rgb(theme::line);
    c[ImGuiCol_SeparatorHovered] = theme::rgb(theme::accent, 0.70f);
    c[ImGuiCol_SeparatorActive] = theme::rgb(theme::accent);
    c[ImGuiCol_ResizeGrip] = theme::rgb(theme::surface_hi, 0.70f);
    c[ImGuiCol_ResizeGripHovered] = theme::rgb(theme::accent, 0.70f);
    c[ImGuiCol_ResizeGripActive] = theme::rgb(theme::accent);
    c[ImGuiCol_Tab] = theme::rgb(theme::mantle);
    c[ImGuiCol_TabHovered] = theme::rgb(theme::accent, 0.45f);
    c[ImGuiCol_TabSelected] = theme::rgb(theme::surface);
    c[ImGuiCol_TabDimmed] = theme::rgb(theme::crust);
    c[ImGuiCol_TabDimmedSelected] = theme::rgb(theme::mantle);
    c[ImGuiCol_PlotLines] = theme::rgb(theme::info);
    c[ImGuiCol_PlotLinesHovered] = theme::rgb(theme::accent_hi);
    c[ImGuiCol_PlotHistogram] = theme::rgb(theme::accent);
    c[ImGuiCol_PlotHistogramHovered] = theme::rgb(theme::accent_hi);
    c[ImGuiCol_TableHeaderBg] = theme::rgb(theme::mantle);
    c[ImGuiCol_TableBorderStrong] = theme::rgb(theme::line);
    c[ImGuiCol_TableBorderLight] = theme::rgb(theme::line, 0.55f);
    c[ImGuiCol_TableRowBg] = theme::rgb(0x000000, 0.f);
    c[ImGuiCol_TableRowBgAlt] = theme::rgb(theme::surface, 0.30f);
    c[ImGuiCol_TextSelectedBg] = theme::rgb(theme::accent, 0.35f);
    c[ImGuiCol_DragDropTarget] = theme::rgb(theme::accent_hi);
    c[ImGuiCol_NavCursor] = theme::rgb(theme::accent);
    c[ImGuiCol_NavWindowingHighlight] = theme::rgb(theme::accent_hi);
    c[ImGuiCol_NavWindowingDimBg] = theme::rgb(theme::crust, 0.55f);
    c[ImGuiCol_ModalWindowDimBg] = theme::rgb(theme::crust, 0.60f);
    // colours added by ImGui 1.9x (left at their blue defaults before: the checked boxes were blue)
    c[ImGuiCol_CheckboxSelectedBg] = theme::rgb(theme::accent, 0.26f);
    c[ImGuiCol_TabSelected] = theme::rgb(theme::surface);
    c[ImGuiCol_TabSelectedOverline] = theme::rgb(theme::accent);
    c[ImGuiCol_TabDimmed] = theme::rgb(theme::crust);
    c[ImGuiCol_TabDimmedSelected] = theme::rgb(theme::mantle);
    c[ImGuiCol_TabDimmedSelectedOverline] = theme::rgb(theme::accent, 0.45f);
    c[ImGuiCol_NavCursor] = theme::rgb(theme::accent);
    c[ImGuiCol_TextLink] = theme::rgb(theme::info);
    c[ImGuiCol_TreeLines] = theme::rgb(theme::line);
    c[ImGuiCol_InputTextCursor] = theme::rgb(theme::accent_hi);
    c[ImGuiCol_DragDropTargetBg] = theme::rgb(theme::accent, 0.12f);
    c[ImGuiCol_UnsavedMarker] = theme::rgb(theme::warning);
}

} // namespace

void set_ui_sound_hook(std::function<void(int)> fn) { g_ui_sound_hook = std::move(fn); }
void set_ui_auto_hooks(std::function<void(const std::filesystem::path&)> shot, std::function<void()> quit) {
    g_auto_shot_hook = std::move(shot);
    g_auto_quit_hook = std::move(quit);
}
bool ui_auto_active() { return g_auto_on; }
void ui_auto_push(const std::string& line) {
    if (!g_auto_init) ui_auto_load();
    UiAutoStep s;
    if (!ui_auto_parse(line, s)) return;
    g_auto.push_back(std::move(s));
    g_auto_on = true; // (from here on the keys and the pointer are the script's, as with OMSI_UI_SCRIPT)
}
bool ui_auto_idle() { return g_auto_i >= g_auto.size(); }

SHORT async_key(const int vk) {
    if (g_speed_test.block_keys) return 0; // (the camera is the test's)
    if (!g_auto_on) return ::GetAsyncKeyState(vk);
    return vk >= 0 && vk < 256 && g_auto_vk[vk] ? static_cast<SHORT>(0x8000) : static_cast<SHORT>(0);
}
HWND front_window() {
    if (!g_auto_on || !ImGui::GetCurrentContext()) return ::GetForegroundWindow();
    return static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
}
void set_ui_polish(bool animations, bool sounds) {
    g_ui_anim_on = animations;
    g_ui_sound_on = sounds && !g_auto_on; // silent while a UI script runs
}

// Editor font accessors (defined in the anonymous namespace above).
ImFont* ui_font_body() { return g_font_body; }
ImFont* ui_font_strong() { return g_font_strong; }
ImFont* ui_font_title() { return g_font_title; }
const char* ui_lang_name(int lang) {
    const char* own = i18n::lang_name(lang);
    unsigned int c = 0;
    if (!g_font_body || ImTextCharFromUtf8(&c, own, nullptr) <= 0) return own;
    return g_font_body->IsGlyphInFont(static_cast<ImWchar>(c)) ? own : i18n::lang_name_en(lang);
}

struct ImGuiOverlay::State {
    Dx12UiHeap heap{};
    bool win32_backend = false;
    bool glfw_backend = false;
    bool gl_backend = false; // OpenGL renderer: ImGui_ImplOpenGL3 instead of ImGui_ImplDX12
};

ImGuiOverlay::~ImGuiOverlay() { shutdown(); }

bool ImGuiOverlay::initialize(GLFWwindow* window, gfx::dx12::HelloO3dRenderer& renderer) {
    shutdown();
    if (!window) return false;

    ID3D12Device* device = renderer.dx12_device();
    ID3D12CommandQueue* queue = renderer.dx12_command_queue();
    if (!device || !queue) {
        log::error("imgui init: DX12 device/queue unavailable");
        return false;
    }

    auto* state = new State{};
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = kImguiSrvCapacity;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(state->heap.srv_heap.GetAddressOf())))) {
        log::error("imgui init: SRV heap failed");
        delete state;
        return false;
    }
    state->heap.srv_cpu = state->heap.srv_heap->GetCPUDescriptorHandleForHeapStart();
    state->heap.srv_gpu = state->heap.srv_heap->GetGPUDescriptorHandleForHeapStart();
    state->heap.srv_stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g_srv_heap = &state->heap;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    // (ImGui's notes for whoever programs go to the log's console: nobody who uses the editor is shown them)
    ImGui::GetIO().ConfigErrorRecoveryEnableTooltip = std::getenv("OMSI_UI_SCRIPT") != nullptr; // (the scripted tests do see them)
    ImGui::GetIO().ConfigDebugHighlightIdConflicts = std::getenv("OMSI_UI_SCRIPT") != nullptr;
    ImGui::GetIO().ConfigErrorRecoveryEnableAssert = false;
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::GetCurrentContext()->ConfigNavWindowingKeyNext = 0; // (Ctrl+Tab turns the piece being moved)
    pin_imgui_ini_next_to_exe();
    apply_editor_theme();
    try_load_editor_font();

    if (!ImGui_ImplGlfw_InitForOther(window, true)) {
        log::error("imgui init: GLFW backend failed");
        g_srv_heap = nullptr;
        ImGui::DestroyContext();
        delete state;
        return false;
    }
    state->glfw_backend = true;

    // (the UI's image slots stay D3D12 descriptors either way; on OpenGL the mirror maps them to GL textures)
    gfx::gl::mirror::add_heap(state->heap.srv_cpu.ptr, state->heap.srv_gpu.ptr, kImguiSrvCapacity,
                              state->heap.srv_stride);
    if (renderer.is_opengl()) {
        if (!ImGui_ImplOpenGL3_Init("#version 330 core")) {
            log::error("imgui init: OpenGL3 backend failed");
            ImGui_ImplGlfw_Shutdown();
            g_srv_heap = nullptr;
            ImGui::DestroyContext();
            delete state;
            return false;
        }
        state->gl_backend = true;
        state_ = state;
        active_ = true;
        renderer.set_imgui_overlay(this);
        log::info("Dear ImGui overlay ready (GLFW + OpenGL3)");
        return true;
    }

    ImGui_ImplDX12_InitInfo dx12_info{};
    dx12_info.Device = device;
    dx12_info.CommandQueue = queue;
    dx12_info.NumFramesInFlight = 2 * static_cast<int>(renderer.dx12_num_frames_in_flight()); // (drawn twice a frame with a second monitor)
    dx12_info.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    dx12_info.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    dx12_info.SrvDescriptorHeap = state->heap.srv_heap.Get();
    dx12_info.SrvDescriptorAllocFn = imgui_srv_alloc;
    dx12_info.SrvDescriptorFreeFn = imgui_srv_free;

    if (!ImGui_ImplDX12_Init(&dx12_info)) {
        log::error("imgui init: DX12 backend failed");
        ImGui_ImplGlfw_Shutdown();
        g_srv_heap = nullptr;
        ImGui::DestroyContext();
        delete state;
        return false;
    }

    state_ = state;
    active_ = true;
    renderer.set_imgui_overlay(this);
    second::init(window, renderer, state->heap.srv_heap.Get());
    log::info("Dear ImGui overlay ready (GLFW + DX12)");
    return true;
}

bool ImGuiOverlay::initialize_win32(HWND__* hwnd, gfx::dx12::HelloO3dRenderer& renderer) {
    shutdown();
    if (!hwnd) return false;
    g_auto_hwnd = hwnd;

    ID3D12Device* device = renderer.dx12_device();
    ID3D12CommandQueue* queue = renderer.dx12_command_queue();
    if (!device || !queue) {
        log::error("imgui win32 init: DX12 device/queue unavailable");
        return false;
    }

    auto* state = new State{};
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = kImguiSrvCapacity;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(state->heap.srv_heap.GetAddressOf())))) {
        log::error("imgui win32 init: SRV heap failed");
        delete state;
        return false;
    }
    state->heap.srv_cpu = state->heap.srv_heap->GetCPUDescriptorHandleForHeapStart();
    state->heap.srv_gpu = state->heap.srv_heap->GetGPUDescriptorHandleForHeapStart();
    state->heap.srv_stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g_srv_heap = &state->heap;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    // (ImGui's notes for whoever programs go to the log's console: nobody who uses the editor is shown them)
    ImGui::GetIO().ConfigErrorRecoveryEnableTooltip = std::getenv("OMSI_UI_SCRIPT") != nullptr; // (the scripted tests do see them)
    ImGui::GetIO().ConfigDebugHighlightIdConflicts = std::getenv("OMSI_UI_SCRIPT") != nullptr;
    ImGui::GetIO().ConfigErrorRecoveryEnableAssert = false;
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::GetCurrentContext()->ConfigNavWindowingKeyNext = 0; // (Ctrl+Tab turns the piece being moved)
    pin_imgui_ini_next_to_exe();
    apply_editor_theme();
    try_load_editor_font();

    if (!ImGui_ImplWin32_Init(hwnd)) {
        log::error("imgui win32 init: Win32 backend failed");
        g_srv_heap = nullptr;
        ImGui::DestroyContext();
        delete state;
        return false;
    }
    state->win32_backend = true;

    ImGui_ImplDX12_InitInfo dx12_info{};
    dx12_info.Device = device;
    dx12_info.CommandQueue = queue;
    dx12_info.NumFramesInFlight = static_cast<int>(renderer.dx12_num_frames_in_flight());
    dx12_info.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    dx12_info.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    dx12_info.SrvDescriptorHeap = state->heap.srv_heap.Get();
    dx12_info.SrvDescriptorAllocFn = imgui_srv_alloc;
    dx12_info.SrvDescriptorFreeFn = imgui_srv_free;
    if (!ImGui_ImplDX12_Init(&dx12_info)) {
        log::error("imgui win32 init: DX12 backend failed");
        ImGui_ImplWin32_Shutdown();
        g_srv_heap = nullptr;
        ImGui::DestroyContext();
        delete state;
        return false;
    }

    state_ = state;
    active_ = true;
    renderer.set_imgui_overlay(this);
    log::info("Dear ImGui overlay ready (Win32 + DX12)");
    return true;
}

void ImGuiOverlay::shutdown() {
    if (!active_) return;
    ini_flush_on_shutdown();
    second::shutdown();
    if (state_->gl_backend) ImGui_ImplOpenGL3_Shutdown();
    else ImGui_ImplDX12_Shutdown();
    if (state_->glfw_backend) ImGui_ImplGlfw_Shutdown();
    if (state_->win32_backend) ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_srv_heap = nullptr;
    delete state_;
    state_ = nullptr;
    active_ = false;
}

void ImGuiOverlay::begin_frame() {
    if (!active_) return;
    if (state_->gl_backend) ImGui_ImplOpenGL3_NewFrame();
    else ImGui_ImplDX12_NewFrame();
    if (state_->glfw_backend) ImGui_ImplGlfw_NewFrame();
    if (state_->win32_backend) ImGui_ImplWin32_NewFrame();
    second::begin_frame();
    ui_auto_frame();
    follow_language_fonts();
    ImGui::NewFrame();
    ini_after_new_frame();
}

void ImGuiOverlay::end_frame_and_build() {
    if (!active_) return;
    if (build_fn_) {
        auto _w_fn = omsi::MainThreadWatchdog::active_scope("imgui.build_fn");
        build_fn_();
    }
    {
        auto _w_pol = omsi::MainThreadWatchdog::active_scope("imgui.polish");
        ui_polish_frame();
    }
    {
        auto _w_render = omsi::MainThreadWatchdog::active_scope("imgui.render_core");
        ImGui::Render();
    }
}

void ImGuiOverlay::set_build_fn(BuildFn fn) { build_fn_ = std::move(fn); }

bool ImGuiOverlay::wants_capture_mouse() const {
    return active_ && ImGui::GetIO().WantCaptureMouse;
}

bool ImGuiOverlay::wants_capture_keyboard() const {
    if (!active_) return false;
    const ImGuiIO& io = ImGui::GetIO();
    return io.WantCaptureKeyboard || io.WantTextInput;
}
bool ImGuiOverlay::wants_text_input() const {
    if (!active_) return false;
    return ImGui::GetIO().WantTextInput;
}

bool ImGuiOverlay::alloc_srv(D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu, D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu) {
    if (!active_ || !state_ || !out_cpu || !out_gpu || !g_srv_heap || g_srv_heap->srv_next >= kImguiSrvCapacity)
        return false;
    imgui_srv_alloc(nullptr, out_cpu, out_gpu);
    return true;
}

void ImGuiOverlay::render_gl() {
    if (!active_ || !state_ || !state_->gl_backend) return;
    auto _w = omsi::MainThreadWatchdog::active_scope("imgui.gl_render_draw_data");
    ImDrawData* draw_data = ImGui::GetDrawData();
    if (!draw_data || draw_data->TotalVtxCount <= 0) return;
    ImGui_ImplOpenGL3_RenderDrawData(draw_data);
}

void ImGuiOverlay::render_dx12(ID3D12GraphicsCommandList* command_list) {
    if (!active_ || !command_list || !state_ || state_->gl_backend) return;
    auto _w = omsi::MainThreadWatchdog::active_scope("imgui.dx12_render_draw_data");
    ImDrawData* draw_data = ImGui::GetDrawData();
    if (!draw_data || draw_data->TotalVtxCount <= 0) return;

    ID3D12DescriptorHeap* heaps[] = {state_->heap.srv_heap.Get()};
    command_list->SetDescriptorHeaps(1, heaps);
    ImGui_ImplDX12_RenderDrawData(draw_data, command_list);
}

} // namespace omsi::ui
